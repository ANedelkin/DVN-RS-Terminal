#include "MainFrame.h"

#include "Events.h"
#include "ProductInfo.h"
#include "SerialSettings.h"
#include "Status.h"

#include <wx/button.h>
#include <wx/clipbrd.h>
#include <wx/combobox.h>
#include <wx/dataobj.h>
#include <wx/event.h>
#include <wx/font.h>
#include <wx/menu.h>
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

const wxColour TX_TEXT(0, 82, 170);
const wxColour RX_TEXT(0, 125, 70);
const wxColour STATUS_TEXT(112, 55, 155);
const wxColour ERROR_TEXT(195, 25, 40);
constexpr std::size_t MAX_COMMAND_HISTORY = 100;
const int ID_HISTORY_COPY_SELECTED = wxWindow::NewControlId();
const int ID_HISTORY_COPY_ALL = wxWindow::NewControlId();
const int ID_HISTORY_CLEAR = wxWindow::NewControlId();

struct WriteCompletion {
	std::uint64_t connectionId = 0;
	std::vector<unsigned char> bytes;
	SerialResult result;
};

struct OpenCompletion {
	std::uint64_t connectionId = 0;
	std::wstring portName;
	std::shared_ptr<SerialPort> port;
	SerialResult result;
};

struct SerialDataEvent {
	std::uint64_t connectionId = 0;
	std::vector<unsigned char> data;
};

struct SerialErrorEvent {
	std::uint64_t connectionId = 0;
	SerialFailure failure;
};

} // namespace

MainFrame::MainFrame()
	: wxFrame(nullptr, wxID_ANY, PRODUCT_NAME) {
	BuildInterface();
	SetSize(wxSize(FromDIP(820), FromDIP(560)));
	SetMinSize(wxSize(FromDIP(580), FromDIP(360)));
	Centre();

	Bind(EVT_SERIAL_DATA, &MainFrame::OnSerialData, this);
	Bind(EVT_SERIAL_ERROR, &MainFrame::OnSerialError, this);
	Bind(EVT_SERIAL_OPEN_COMPLETE, &MainFrame::OnSerialOpenComplete, this);
	Bind(EVT_SERIAL_WRITE_COMPLETE, &MainFrame::OnSerialWriteComplete, this);
	Bind(wxEVT_CLOSE_WINDOW, &MainFrame::OnFrameClose, this);

	RefreshPorts();
	UpdateControls();
}

MainFrame::~MainFrame() {
	shuttingDown_ = true;
	if (activeOpenCancelled_) activeOpenCancelled_->store(true);
	for (auto& thread : openThreads_)
		if (thread.joinable()) CancelSynchronousIo(thread.native_handle());
	for (auto& thread : openThreads_)
		if (thread.joinable()) thread.join();
	if (serialPort_) serialPort_->Close();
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
	closeButton_ = new wxButton(contentPanel, wxID_ANY, "Cancel");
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
	historyMenu_ = std::make_unique<wxMenu>();
	historyMenu_->Append(ID_HISTORY_COPY_SELECTED, "Copy selected");
	historyMenu_->Append(ID_HISTORY_COPY_ALL, "Copy all");
	historyMenu_->AppendSeparator();
	historyMenu_->Append(ID_HISTORY_CLEAR, "Clear history...");
	input_ = new wxTextCtrl(contentPanel, wxID_ANY, wxEmptyString,
		wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER);
	wxFont terminalFont = history_->GetFont();
	terminalFont.SetFamily(wxFONTFAMILY_TELETYPE);
	terminalFont.SetPointSize(terminalFont.GetPointSize() + 1);
	history_->SetFont(terminalFont);
	input_->SetFont(terminalFont);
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
	history_->Bind(wxEVT_KEY_DOWN, &MainFrame::OnHistoryKeyDown, this);
	history_->Bind(wxEVT_CONTEXT_MENU, &MainFrame::OnHistoryContextMenu, this);
	historyMenu_->Bind(wxEVT_MENU, &MainFrame::OnHistoryCopySelected, this,
		ID_HISTORY_COPY_SELECTED);
	historyMenu_->Bind(wxEVT_MENU, &MainFrame::OnHistoryCopyAll, this,
		ID_HISTORY_COPY_ALL);
	historyMenu_->Bind(wxEVT_MENU, &MainFrame::OnHistoryClear, this,
		ID_HISTORY_CLEAR);
	portChoice_->Bind(wxEVT_COMBOBOX_DROPDOWN,
		&MainFrame::OnPortDropdown, this);
	portChoice_->Bind(wxEVT_COMBOBOX, &MainFrame::OnPortSelected, this);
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
		SetConnectionStatus("Disconnected");
}

void MainFrame::UpdateControls() {
	const bool disconnected = state_ == ConnectionState::Disconnected;
	const bool queued = state_ == ConnectionState::Queued;
	const bool opening = state_ == ConnectionState::Opening;
	const bool connected = state_ == ConnectionState::Connected;
	portChoice_->Enable(disconnected || queued);
	openButton_->Enable(disconnected && !ports_.empty() &&
		portChoice_->GetSelection() != wxNOT_FOUND);
	closeButton_->SetLabel(connected ? "Close" : "Cancel");
	closeButton_->Enable(queued || opening || connected);
	input_->Enable(connected);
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
	if (state_ != ConnectionState::Connected || sendInProgress_) return;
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
			SetConnectionStatus("Connected to " + connectedPort_);
			wxBell();
			return;
		}
		bytes.push_back(static_cast<unsigned char>(value));
	}
	bytes.push_back(SerialSettings::TransmitTerminator);

	AddCommandToHistory(inputText);
	input_->Clear();
	if (sendThread_.joinable()) sendThread_.join();
	sendInProgress_ = true;
	SetConnectionStatus("Sending...");
	UpdateControls();
	input_->SetFocus();
	const auto port = serialPort_;
	const std::uint64_t connectionId = activeConnectionId_;
	sendThread_ = std::thread([this, port, connectionId,
		bytes = std::move(bytes)]() mutable {
		SerialResult result = port->WriteAll(bytes);
		auto* event = new wxThreadEvent(EVT_SERIAL_WRITE_COMPLETE);
		event->SetPayload(WriteCompletion{ connectionId, std::move(bytes),
			std::move(result) });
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

void MainFrame::QueueSerialData(std::uint64_t connectionId,
	std::vector<unsigned char> data) {
	auto* event = new wxThreadEvent(EVT_SERIAL_DATA);
	event->SetPayload(SerialDataEvent{ connectionId, std::move(data) });
	wxQueueEvent(this, event);
}

void MainFrame::QueueSerialError(std::uint64_t connectionId,
	SerialFailure failure) {
	auto* event = new wxThreadEvent(EVT_SERIAL_ERROR);
	event->SetPayload(SerialErrorEvent{ connectionId, std::move(failure) });
	wxQueueEvent(this, event);
}

void MainFrame::AppendBytes(HistoryType type,
	const std::vector<unsigned char>& bytes) {
	const wxColour normal = type == HistoryType::Transmit ? TX_TEXT : RX_TEXT;
	bool& previousWasCarriageReturn = type == HistoryType::Transmit
		? transmitEndedWithCarriageReturn_
		: receiveEndedWithCarriageReturn_;

	for (const unsigned char byte : bytes) {
		// Treat CRLF as one line ending, including when it is split across chunks.
		if (byte == '\n' && previousWasCarriageReturn) {
			previousWasCarriageReturn = false;
			continue;
		}
		previousWasCarriageReturn = byte == '\r';

		StartHistoryRow(type);
		if (byte == '\r' || byte == '\n') {
			history_->AppendText("\n");
			atLineStart_ = true;
			continue;
		}

		const char character = static_cast<char>(byte);
		AppendStyled(wxString::From8BitData(&character, 1), normal);
	}
	history_->ShowPosition(history_->GetLastPosition());
}

void MainFrame::AppendStatus(const wxString& text, bool error) {
	StartHistoryRow(error ? HistoryType::Error : HistoryType::Status);
	AppendStyled(text, error ? ERROR_TEXT : STATUS_TEXT);
	history_->AppendText("\n");
	atLineStart_ = true;
	history_->ShowPosition(history_->GetLastPosition());
}

void MainFrame::StartHistoryRow(HistoryType type) {
	if (!atLineStart_ && currentHistoryType_ != type) {
		history_->AppendText("\n");
		atLineStart_ = true;
	}
	if (!atLineStart_) return;

	wxString prefix;
	wxColour colour;
	switch (type) {
	case HistoryType::Transmit:
		prefix = "TX: ";
		colour = TX_TEXT;
		break;
	case HistoryType::Receive:
		prefix = "RX: ";
		colour = RX_TEXT;
		break;
	case HistoryType::Status:
		prefix = "STATUS: ";
		colour = STATUS_TEXT;
		break;
	case HistoryType::Error:
		prefix = "ERROR: ";
		colour = ERROR_TEXT;
		break;
	default:
		return;
	}

	const bool showLabel = currentHistoryType_ != type;
	AppendStyled(showLabel ? prefix : wxString(' ', prefix.length()), colour,
		showLabel);
	atLineStart_ = false;
	currentHistoryType_ = type;
}

void MainFrame::AppendStyled(const wxString& text, const wxColour& colour,
	bool bold) {
	wxFont font = history_->GetFont();
	font.SetWeight(bold ? wxFONTWEIGHT_BOLD : wxFONTWEIGHT_NORMAL);
	history_->SetDefaultStyle(wxTextAttr(colour, wxNullColour, font));
	history_->AppendText(text);
}

void MainFrame::StartOpen(const std::wstring& portName) {
	const std::uint64_t connectionId = nextConnectionId_++;
	auto cancelled = std::make_shared<std::atomic_bool>(false);
	auto port = std::make_shared<SerialPort>(
		[this, connectionId](std::vector<unsigned char> data) {
			QueueSerialData(connectionId, std::move(data));
		},
		[this, connectionId](SerialFailure failure) {
			QueueSerialError(connectionId, std::move(failure));
		});
	state_ = ConnectionState::Opening;
	activeOpenId_ = connectionId;
	activeOpenCancelled_ = cancelled;
	SetConnectionStatus("Disconnected");
	UpdateControls();
	openThreads_.emplace_back([this, connectionId, portName, port, cancelled]() {
		SerialResult result = port->Open(portName, *cancelled);
		if (result.ok && cancelled->load()) port->Close();
		auto* event = new wxThreadEvent(EVT_SERIAL_OPEN_COMPLETE);
		event->SetPayload(OpenCompletion{ connectionId, portName, port,
			std::move(result) });
		wxQueueEvent(this, event);
	});
}

void MainFrame::OnOpen(wxCommandEvent&) {
	const int selection = portChoice_->GetSelection();
	if (selection == wxNOT_FOUND ||
		static_cast<std::size_t>(selection) >= ports_.size()) return;

	const std::wstring portName = ports_[selection].name;
	if (cleanupOpenId_ != 0) {
		queuedOpen_ = true;
		queuedPortName_ = portName;
		state_ = ConnectionState::Queued;
		SetConnectionStatus("Disconnected");
		UpdateControls();
		return;
	}
	StartOpen(portName);
}

void MainFrame::OnClosePort(wxCommandEvent&) {
	if (state_ == ConnectionState::Queued) {
		queuedOpen_ = false;
		queuedPortName_.clear();
		state_ = ConnectionState::Disconnected;
		AppendStatus("Queued connection attempt cancelled");
		SetConnectionStatus("Disconnected");
		UpdateControls();
		return;
	}
	if (state_ == ConnectionState::Opening) {
		activeOpenCancelled_->store(true);
		if (!openThreads_.empty() && openThreads_.back().joinable())
			CancelSynchronousIo(openThreads_.back().native_handle());
		cleanupOpenId_ = activeOpenId_;
		activeOpenId_ = 0;
		activeOpenCancelled_.reset();
		state_ = ConnectionState::Disconnected;
		connectedPort_.clear();
		AppendStatus("Connection attempt cancelled");
		SetConnectionStatus("Disconnected");
		UpdateControls();
		return;
	}
	if (state_ != ConnectionState::Connected) return;
	state_ = ConnectionState::Closing;
	UpdateControls();
	serialPort_->Close();
	if (sendThread_.joinable()) sendThread_.join();
	sendInProgress_ = false;
	serialPort_.reset();
	activeConnectionId_ = 0;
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

void MainFrame::OnHistoryKeyDown(wxKeyEvent& event) {
	// Selecting the entire terminal log currently destabilizes the application.
	// Keep Ctrl+A disabled until selection handling is fixed separately.
	if (event.ControlDown() && event.GetKeyCode() == 'A') return;
	event.Skip();
}

void MainFrame::OnHistoryContextMenu(wxContextMenuEvent& event) {
	long selectionStart = 0;
	long selectionEnd = 0;
	history_->GetSelection(&selectionStart, &selectionEnd);

	historyMenu_->Enable(ID_HISTORY_COPY_SELECTED,
		selectionStart != selectionEnd);
	historyMenu_->Enable(ID_HISTORY_COPY_ALL, !history_->IsEmpty());
	historyMenu_->Enable(ID_HISTORY_CLEAR, !history_->IsEmpty());

	// Make the frame the native popup owner. A text-control owner makes Windows
	// keep the I-beam cursor over menu items and can leave stale menu state.
	wxPoint position = event.GetPosition();
	if (position == wxDefaultPosition)
		position = history_->ClientToScreen(wxPoint(FromDIP(8), FromDIP(8)));
	PopupMenu(historyMenu_.get(), ScreenToClient(position));
}

void MainFrame::OnHistoryCopySelected(wxCommandEvent&) {
	history_->Copy();
}

void MainFrame::OnHistoryCopyAll(wxCommandEvent&) {
	if (history_->IsEmpty() || !wxTheClipboard->Open()) return;
	wxTheClipboard->SetData(new wxTextDataObject(history_->GetValue()));
	wxTheClipboard->Close();
}

void MainFrame::OnHistoryClear(wxCommandEvent&) {
	const int answer = wxMessageBox(
		"Clear all terminal history? This cannot be undone.",
		"Clear history", wxYES_NO | wxNO_DEFAULT | wxICON_WARNING, this);
	if (answer != wxYES) return;

	history_->Clear();
	currentHistoryType_ = HistoryType::None;
	atLineStart_ = true;
	transmitEndedWithCarriageReturn_ = false;
	receiveEndedWithCarriageReturn_ = false;
}

void MainFrame::OnPortDropdown(wxCommandEvent& event) {
	if (state_ == ConnectionState::Disconnected ||
		state_ == ConnectionState::Queued) {
		RefreshPorts();
		UpdateControls();
	}
	event.Skip();
}

void MainFrame::OnPortSelected(wxCommandEvent& event) {
	if (state_ == ConnectionState::Queued) {
		const int selection = portChoice_->GetSelection();
		if (selection != wxNOT_FOUND &&
			static_cast<std::size_t>(selection) < ports_.size()) {
			queuedPortName_ = ports_[selection].name;
			SetConnectionStatus("Disconnected");
		}
	}
	event.Skip();
}

void MainFrame::OnSerialData(wxThreadEvent& event) {
	SerialDataEvent data = event.GetPayload<SerialDataEvent>();
	if (state_ != ConnectionState::Connected ||
		data.connectionId != activeConnectionId_) return;
	AppendBytes(HistoryType::Receive, data.data);
}

void MainFrame::OnSerialError(wxThreadEvent& event) {
	SerialErrorEvent error = event.GetPayload<SerialErrorEvent>();
	if (shuttingDown_ || state_ == ConnectionState::Closing ||
		state_ == ConnectionState::Disconnected ||
		error.connectionId != activeConnectionId_) return;
	const wxString message = FormatSerialFailure(error.failure);
	AppendStatus(message, true);
	state_ = ConnectionState::Closing;
	serialPort_->Close();
	if (sendThread_.joinable()) sendThread_.join();
	sendInProgress_ = false;
	serialPort_.reset();
	activeConnectionId_ = 0;
	state_ = ConnectionState::Disconnected;
	connectedPort_.clear();
	SetConnectionStatus("Disconnected");
	UpdateControls();
	wxMessageBox(message, "Serial communication error", wxOK | wxICON_ERROR,
		this);
}

void MainFrame::OnSerialOpenComplete(wxThreadEvent& event) {
	OpenCompletion completion = event.GetPayload<OpenCompletion>();

	if (shuttingDown_) return;
	if (completion.connectionId == cleanupOpenId_) {
		cleanupOpenId_ = 0;
		if (queuedOpen_) {
			const std::wstring portName = std::move(queuedPortName_);
			queuedOpen_ = false;
			queuedPortName_.clear();
			StartOpen(portName);
		}
		else {
			UpdateControls();
		}
		return;
	}
	if (completion.connectionId != activeOpenId_) return;
	activeOpenId_ = 0;
	activeOpenCancelled_.reset();

	if (!completion.result.ok) {
		state_ = ConnectionState::Disconnected;
		const wxString message = FormatSerialFailure(completion.result.failure);
		AppendStatus(message, true);
		connectedPort_.clear();
		SetConnectionStatus("Disconnected");
		UpdateControls();
		wxMessageBox(message, "Unable to open port", wxOK | wxICON_ERROR, this);
		return;
	}

	state_ = ConnectionState::Connected;
	serialPort_ = std::move(completion.port);
	activeConnectionId_ = completion.connectionId;
	transmitEndedWithCarriageReturn_ = false;
	receiveEndedWithCarriageReturn_ = false;
	connectedPort_ = wxString(completion.portName);
	AppendStatus("Connected to " + connectedPort_);
	SetConnectionStatus("Connected to " + connectedPort_);
	UpdateControls();
	input_->SetFocus();
}

void MainFrame::OnSerialWriteComplete(wxThreadEvent& event) {
	if (sendThread_.joinable()) sendThread_.join();
	sendInProgress_ = false;
	WriteCompletion completion = event.GetPayload<WriteCompletion>();
	if (shuttingDown_ || state_ != ConnectionState::Connected ||
		completion.connectionId != activeConnectionId_) return;
	if (!completion.result.ok) {
		const wxString message = FormatSerialFailure(completion.result.failure);
		AppendStatus(message, true);
		state_ = ConnectionState::Closing;
		serialPort_->Close();
		serialPort_.reset();
		activeConnectionId_ = 0;
		state_ = ConnectionState::Disconnected;
		connectedPort_.clear();
		SetConnectionStatus("Disconnected");
		UpdateControls();
		wxMessageBox(message, "Serial write error", wxOK | wxICON_ERROR, this);
		return;
	}

	AppendBytes(HistoryType::Transmit, completion.bytes);
	SetConnectionStatus("Connected to " + connectedPort_);
	UpdateControls();
	CallAfter([this]() {
		if (!input_->IsEnabled()) return;
		input_->SetFocus();
		input_->Refresh();
		input_->Update();
	});
}

void MainFrame::OnFrameClose(wxCloseEvent& event) {
	shuttingDown_ = true;
	queuedOpen_ = false;
	queuedPortName_.clear();
	if (activeOpenCancelled_) activeOpenCancelled_->store(true);
	for (auto& thread : openThreads_)
		if (thread.joinable()) CancelSynchronousIo(thread.native_handle());
	state_ = ConnectionState::Closing;
	UpdateControls();
	for (auto& thread : openThreads_)
		if (thread.joinable()) thread.join();
	if (serialPort_) serialPort_->Close();
	if (sendThread_.joinable()) sendThread_.join();
	sendInProgress_ = false;
	event.Skip();
}
