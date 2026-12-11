#include "MainFrame.h"

#include "Events.h"
#include "ProductInfo.h"
#include "SerialSettings.h"
#include "Status.h"

#include <wx/button.h>
#include <wx/combobox.h>
#include <wx/event.h>
#include <wx/msgdlg.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/statline.h>
#include <wx/stattext.h>
#include <wx/settings.h>
#include <wx/textctrl.h>

#include <cstdint>
#include <utility>

namespace {

const wxColour TX_TEXT(24, 76, 130);
const wxColour RX_TEXT(25, 112, 62);
const wxColour TX_ESCAPE(123, 44, 191);
const wxColour RX_ESCAPE(179, 107, 0);
const wxColour STATUS_TEXT(90, 90, 90);
const wxColour ERROR_TEXT(180, 35, 35);
constexpr std::size_t MAX_COMMAND_HISTORY = 100;

struct WriteCompletion {
	std::vector<unsigned char> bytes;
	SerialResult result;
};

wxString EscapeByte(unsigned char byte) {
	switch (byte) {
	case '\r': return "\\r";
	case '\n': return "\\n";
	case '\t': return "\\t";
	case '\0': return "\\0";
	default: return wxString::Format("\\x%02X", static_cast<unsigned int>(byte));
	}
}

bool IsOrdinaryByte(unsigned char byte) {
	return byte >= 0x20 && byte <= 0x7E;
}

} // namespace

MainFrame::MainFrame()
	: wxFrame(nullptr, wxID_ANY, PRODUCT_NAME),
	serialPort_(
		[this](std::vector<unsigned char> data) {
			QueueSerialData(std::move(data));
		},
		[this](SerialFailure failure) {
			QueueSerialError(std::move(failure));
		}) {
	BuildInterface();
	SetSize(wxSize(FromDIP(820), FromDIP(560)));
	SetMinSize(wxSize(FromDIP(580), FromDIP(360)));
	Centre();

	Bind(EVT_SERIAL_DATA, &MainFrame::OnSerialData, this);
	Bind(EVT_SERIAL_ERROR, &MainFrame::OnSerialError, this);
	Bind(EVT_SERIAL_WRITE_COMPLETE, &MainFrame::OnSerialWriteComplete, this);
	Bind(wxEVT_CLOSE_WINDOW, &MainFrame::OnFrameClose, this);

	RefreshPorts();
	UpdateControls();
}

MainFrame::~MainFrame() {
	shuttingDown_ = true;
	serialPort_.Close();
	if (sendThread_.joinable()) sendThread_.join();
}

void MainFrame::BuildInterface() {
	auto* rootPanel = new wxPanel(this);
	auto* outerSizer = new wxBoxSizer(wxVERTICAL);
	auto* contentPanel = new wxPanel(rootPanel);
	auto* contentSizer = new wxBoxSizer(wxVERTICAL);
	auto* connectionSizer = new wxBoxSizer(wxHORIZONTAL);
	auto* inputSizer = new wxBoxSizer(wxHORIZONTAL);

	connectionSizer->Add(new wxStaticText(contentPanel, wxID_ANY, "Port:"), 0,
		wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(3));
	portChoice_ = new wxComboBox(contentPanel, wxID_ANY, wxEmptyString,
		wxDefaultPosition, wxSize(FromDIP(110), -1), 0, nullptr, wxCB_READONLY);
	connectionSizer->Add(portChoice_, 0, wxRIGHT, FromDIP(4));
	openButton_ = new wxButton(contentPanel, wxID_ANY, "Open");
	closeButton_ = new wxButton(contentPanel, wxID_ANY, "Close");
	connectionSizer->Add(openButton_, 0, wxRIGHT, FromDIP(3));
	connectionSizer->Add(closeButton_, 0, wxRIGHT, FromDIP(5));
	connectionSizer->Add(new wxStaticLine(contentPanel, wxID_ANY, wxDefaultPosition,
		wxSize(-1, FromDIP(24)), wxLI_VERTICAL), 0,
		wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(5));
	connectionStatus_ = new wxStaticText(contentPanel, wxID_ANY, "Disconnected",
		wxDefaultPosition, wxSize(FromDIP(260), -1));
	connectionSizer->Add(connectionStatus_, 0, wxALIGN_CENTER_VERTICAL);

	history_ = new wxTextCtrl(contentPanel, wxID_ANY, wxEmptyString,
		wxDefaultPosition, wxDefaultSize,
		wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH);
	input_ = new wxTextCtrl(contentPanel, wxID_ANY, wxEmptyString,
		wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER);
	sendButton_ = new wxButton(contentPanel, wxID_ANY, "Send");
	inputSizer->Add(input_, 1, wxRIGHT, FromDIP(4));
	inputSizer->Add(sendButton_, 0);

	contentSizer->Add(connectionSizer, 0, wxEXPAND);
	contentSizer->Add(history_, 1, wxEXPAND | wxTOP, FromDIP(5));
	contentSizer->Add(inputSizer, 0, wxEXPAND | wxTOP, FromDIP(5));
	contentPanel->SetSizer(contentSizer);

	outerSizer->Add(contentPanel, 1, wxEXPAND | wxALL, FromDIP(10));
	rootPanel->SetSizer(outerSizer);

	openButton_->Bind(wxEVT_BUTTON, &MainFrame::OnOpen, this);
	closeButton_->Bind(wxEVT_BUTTON, &MainFrame::OnClosePort, this);
	sendButton_->Bind(wxEVT_BUTTON, &MainFrame::OnSend, this);
	input_->Bind(wxEVT_TEXT_ENTER, &MainFrame::OnInputEnter, this);
	input_->Bind(wxEVT_KEY_DOWN, &MainFrame::OnInputKeyDown, this);
	portChoice_->Bind(wxEVT_COMBOBOX_DROPDOWN,
		&MainFrame::OnPortDropdown, this);
}

void MainFrame::RefreshPorts() {
	std::wstring selected;
	const int previousSelection = portChoice_->GetSelection();
	if (previousSelection != wxNOT_FOUND &&
		static_cast<std::size_t>(previousSelection) < ports_.size())
		selected = ports_[previousSelection].name;

	ports_ = SerialPort::EnumeratePorts();
	portChoice_->Clear();
	int selection = wxNOT_FOUND;
	for (std::size_t index = 0; index < ports_.size(); ++index) {
		portChoice_->Append(wxString(ports_[index].displayName));
		if (ports_[index].name == selected) selection = static_cast<int>(index);
	}
	if (selection == wxNOT_FOUND && !ports_.empty()) selection = 0;
	if (selection != wxNOT_FOUND) portChoice_->SetSelection(selection);
	if (ports_.empty() && state_ == ConnectionState::Disconnected)
		SetConnectionStatus("Disconnected - no COM ports found");
}

void MainFrame::UpdateControls() {
	const bool disconnected = state_ == ConnectionState::Disconnected;
	const bool connected = state_ == ConnectionState::Connected;
	portChoice_->Enable(disconnected);
	openButton_->Enable(disconnected && !ports_.empty() &&
		portChoice_->GetSelection() != wxNOT_FOUND);
	closeButton_->Enable(connected);
	input_->Enable(connected && !sendInProgress_);
	sendButton_->Enable(connected && !sendInProgress_);
}

void MainFrame::SetConnectionStatus(const wxString& text) {
	connectionStatus_->SetLabel(text);
	connectionStatus_->SetForegroundColour(text.StartsWith("Connected")
		? RX_TEXT
		: wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT));
	connectionStatus_->Refresh();
}

void MainFrame::SendInput() {
	if (state_ != ConnectionState::Connected) return;
	const wxString inputText = input_->GetValue();
	if (inputText.empty()) return;

	std::vector<unsigned char> bytes;
	bytes.reserve(inputText.size() + 1);
	for (std::size_t index = 0; index < inputText.size(); ++index) {
		const wxUniChar character = inputText[index];
		const std::uint32_t value = character.GetValue();
		if (value > 0x7F) {
			const wxString message = "Only ASCII characters can be sent.";
			AppendStatus(message, true);
			SetConnectionStatus(message);
			wxBell();
			return;
		}
		bytes.push_back(static_cast<unsigned char>(value));
	}
	bytes.push_back(SerialSettings::TransmitTerminator);

	AddCommandToHistory(inputText);
	if (sendThread_.joinable()) sendThread_.join();
	sendInProgress_ = true;
	SetConnectionStatus("Sending...");
	UpdateControls();
	sendThread_ = std::thread([this, bytes = std::move(bytes)]() mutable {
		SerialResult result = serialPort_.WriteAll(bytes);
		auto* event = new wxThreadEvent(EVT_SERIAL_WRITE_COMPLETE);
		event->SetPayload(WriteCompletion{ std::move(bytes), std::move(result) });
		wxQueueEvent(this, event);
	});
}

void MainFrame::AddCommandToHistory(const wxString& command) {
	if (commandHistory_.size() == MAX_COMMAND_HISTORY)
		commandHistory_.erase(commandHistory_.begin());
	commandHistory_.push_back(command);
	historyIndex_ = commandHistory_.size();
	historyDraft_.clear();
}

void MainFrame::NavigateCommandHistory(int direction) {
	if (commandHistory_.empty()) return;

	if (direction < 0) {
		if (historyIndex_ == commandHistory_.size())
			historyDraft_ = input_->GetValue();
		if (historyIndex_ > 0) --historyIndex_;
	}
	else if (historyIndex_ < commandHistory_.size()) {
		++historyIndex_;
	}

	if (historyIndex_ == commandHistory_.size())
		input_->ChangeValue(historyDraft_);
	else
		input_->ChangeValue(commandHistory_[historyIndex_]);
	input_->SetInsertionPointEnd();
}

void MainFrame::QueueSerialData(std::vector<unsigned char> data) {
	auto* event = new wxThreadEvent(EVT_SERIAL_DATA);
	event->SetPayload(std::move(data));
	wxQueueEvent(this, event);
}

void MainFrame::QueueSerialError(SerialFailure failure) {
	auto* event = new wxThreadEvent(EVT_SERIAL_ERROR);
	event->SetPayload(std::move(failure));
	wxQueueEvent(this, event);
}

void MainFrame::AppendBytes(Direction direction,
	const std::vector<unsigned char>& bytes) {
	const wxColour normal = direction == Direction::Transmit ? TX_TEXT : RX_TEXT;
	const wxColour escaped =
		direction == Direction::Transmit ? TX_ESCAPE : RX_ESCAPE;

	for (const unsigned char byte : bytes) {
		StartHistoryRow(direction);
		if (IsOrdinaryByte(byte)) {
			const char character = static_cast<char>(byte);
			AppendStyled(wxString::From8BitData(&character, 1), normal);
		}
		else {
			AppendStyled(EscapeByte(byte), escaped);
			if (byte == '\r') {
				history_->AppendText("\n");
				atLineStart_ = true;
				currentDirection_ = Direction::None;
			}
		}
	}
	history_->ShowPosition(history_->GetLastPosition());
}

void MainFrame::AppendStatus(const wxString& text, bool error) {
	if (!atLineStart_) history_->AppendText("\n");
	AppendStyled(error ? "ERROR " : "STATUS ", error ? ERROR_TEXT : STATUS_TEXT);
	AppendStyled(text, error ? ERROR_TEXT : STATUS_TEXT);
	history_->AppendText("\n");
	atLineStart_ = true;
	currentDirection_ = Direction::None;
	history_->ShowPosition(history_->GetLastPosition());
}

void MainFrame::StartHistoryRow(Direction direction) {
	if (!atLineStart_ && currentDirection_ != direction) {
		history_->AppendText("\n");
		atLineStart_ = true;
	}
	if (!atLineStart_) return;

	const bool transmit = direction == Direction::Transmit;
	AppendStyled(transmit ? "TX " : "RX ", transmit ? TX_TEXT : RX_TEXT);
	atLineStart_ = false;
	currentDirection_ = direction;
}

void MainFrame::AppendStyled(const wxString& text, const wxColour& colour) {
	history_->SetDefaultStyle(wxTextAttr(colour));
	history_->AppendText(text);
}

void MainFrame::OnOpen(wxCommandEvent&) {
	const int selection = portChoice_->GetSelection();
	if (selection == wxNOT_FOUND ||
		static_cast<std::size_t>(selection) >= ports_.size()) return;

	const std::wstring portName = ports_[selection].name;
	state_ = ConnectionState::Opening;
	SetConnectionStatus("Opening " + wxString(portName) + "...");
	UpdateControls();

	const SerialResult result = serialPort_.Open(portName);
	if (!result.ok) {
		state_ = ConnectionState::Disconnected;
		const wxString message = FormatSerialFailure(result.failure);
		AppendStatus(message, true);
		connectedPort_.clear();
		SetConnectionStatus("Disconnected");
		UpdateControls();
		wxMessageBox(message, "Unable to open port", wxOK | wxICON_ERROR, this);
		return;
	}

	state_ = ConnectionState::Connected;
	connectedPort_ = wxString(portName);
	AppendStatus("Connected to " + wxString(portName));
	SetConnectionStatus("Connected to " + connectedPort_);
	UpdateControls();
	input_->SetFocus();
}

void MainFrame::OnClosePort(wxCommandEvent&) {
	if (state_ != ConnectionState::Connected) return;
	state_ = ConnectionState::Closing;
	UpdateControls();
	serialPort_.Close();
	if (sendThread_.joinable()) sendThread_.join();
	sendInProgress_ = false;
	state_ = ConnectionState::Disconnected;
	connectedPort_.clear();
	AppendStatus("Disconnected");
	SetConnectionStatus("Disconnected");
	UpdateControls();
}

void MainFrame::OnSend(wxCommandEvent&) {
	SendInput();
}

void MainFrame::OnInputEnter(wxCommandEvent&) {
	SendInput();
}

void MainFrame::OnInputKeyDown(wxKeyEvent& event) {
	if (event.GetKeyCode() == WXK_UP) {
		NavigateCommandHistory(-1);
		return;
	}
	if (event.GetKeyCode() == WXK_DOWN) {
		NavigateCommandHistory(1);
		return;
	}
	event.Skip();
}

void MainFrame::OnPortDropdown(wxCommandEvent& event) {
	if (state_ == ConnectionState::Disconnected) {
		RefreshPorts();
		UpdateControls();
	}
	event.Skip();
}

void MainFrame::OnSerialData(wxThreadEvent& event) {
	AppendBytes(Direction::Receive,
		event.GetPayload<std::vector<unsigned char>>());
}

void MainFrame::OnSerialError(wxThreadEvent& event) {
	if (shuttingDown_ || state_ == ConnectionState::Closing ||
		state_ == ConnectionState::Disconnected) return;
	const SerialFailure failure = event.GetPayload<SerialFailure>();
	const wxString message = FormatSerialFailure(failure);
	AppendStatus(message, true);
	state_ = ConnectionState::Closing;
	serialPort_.Close();
	if (sendThread_.joinable()) sendThread_.join();
	sendInProgress_ = false;
	state_ = ConnectionState::Disconnected;
	connectedPort_.clear();
	SetConnectionStatus("Disconnected - communication error");
	UpdateControls();
	wxMessageBox(message, "Serial communication error", wxOK | wxICON_ERROR,
		this);
}

void MainFrame::OnSerialWriteComplete(wxThreadEvent& event) {
	if (sendThread_.joinable()) sendThread_.join();
	sendInProgress_ = false;
	input_->Clear();
	if (shuttingDown_ || state_ != ConnectionState::Connected) return;

	WriteCompletion completion = event.GetPayload<WriteCompletion>();
	if (!completion.result.ok) {
		const wxString message = FormatSerialFailure(completion.result.failure);
		AppendStatus(message, true);
		state_ = ConnectionState::Closing;
		serialPort_.Close();
		state_ = ConnectionState::Disconnected;
		connectedPort_.clear();
		SetConnectionStatus("Disconnected - write error");
		UpdateControls();
		wxMessageBox(message, "Serial write error", wxOK | wxICON_ERROR, this);
		return;
	}

	AppendBytes(Direction::Transmit, completion.bytes);
	input_->SetFocus();
	SetConnectionStatus("Connected to " + connectedPort_);
	UpdateControls();
}

void MainFrame::OnFrameClose(wxCloseEvent& event) {
	shuttingDown_ = true;
	state_ = ConnectionState::Closing;
	UpdateControls();
	serialPort_.Close();
	if (sendThread_.joinable()) sendThread_.join();
	sendInProgress_ = false;
	event.Skip();
}
