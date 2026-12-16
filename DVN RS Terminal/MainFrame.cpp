#include "MainFrame.h"

#include "InputContextMenu.h"
#include "ProductInfo.h"
#include "SerialPort.h"
#include "SerialSession.h"
#include "SerialSettings.h"
#include "Status.h"
#include "TerminalHistoryView.h"

#include <wx/button.h>
#include <wx/combobox.h>
#include <wx/event.h>
#include <wx/icon.h>
#include <wx/msgdlg.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/statline.h>
#include <wx/stattext.h>
#include <wx/settings.h>
#include <wx/textctrl.h>
#include <wx/timer.h>

#include <cstdint>
#include <utility>

wxDECLARE_EVENT(EVT_SHUTDOWN_COMPLETE, wxThreadEvent);
wxDEFINE_EVENT(EVT_SHUTDOWN_COMPLETE, wxThreadEvent);

namespace {

const wxColour CONNECTED_TEXT(0, 125, 70);

} // namespace

MainFrame::MainFrame()
	: wxFrame(nullptr, wxID_ANY, PRODUCT_NAME),
	  session_(std::make_unique<SerialSession>(*this)),
	  shutdownTimer_(std::make_unique<wxTimer>(this)) {
	SetIcon(wxICON(app_icon));
	BuildInterface();
	SetSize(wxSize(FromDIP(820), FromDIP(560)));
	SetMinSize(wxSize(FromDIP(580), FromDIP(360)));
	Centre();

	Bind(EVT_SERIAL_SESSION_STATE_CHANGED,
		&MainFrame::OnSessionStateChanged, this);
	Bind(EVT_SERIAL_SESSION_DATA_RECEIVED,
		&MainFrame::OnSessionDataReceived, this);
	Bind(EVT_SERIAL_SESSION_BYTES_SENT,
		&MainFrame::OnSessionBytesSent, this);
	Bind(EVT_SERIAL_SESSION_ERROR, &MainFrame::OnSessionError, this);
	Bind(wxEVT_CLOSE_WINDOW, &MainFrame::OnFrameClose, this);
	Bind(wxEVT_TIMER, &MainFrame::OnShutdownDelay, this,
		shutdownTimer_->GetId());
	Bind(EVT_SHUTDOWN_COMPLETE, &MainFrame::OnShutdownComplete, this);

	RefreshPorts();
	UpdateControls();
}

MainFrame::~MainFrame() {
	shutdownTimer_->Stop();
	if (shutdownThread_.joinable()) shutdownThread_.join();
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
	connectionSizer->Add(new wxStaticLine(contentPanel, wxID_ANY,
		wxDefaultPosition, wxSize(-1, FromDIP(24)), wxLI_VERTICAL), 0,
		wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(5));
	connectionStatus_ = new wxStaticText(contentPanel, wxID_ANY, "Disconnected",
		wxDefaultPosition, wxSize(FromDIP(260), -1));
	connectionSizer->Add(connectionStatus_, 0, wxALIGN_CENTER_VERTICAL);

	history_ = new TerminalHistoryView(contentPanel);
	input_ = new wxTextCtrl(contentPanel, wxID_ANY, wxEmptyString,
		wxDefaultPosition, wxDefaultSize, wxTE_PROCESS_ENTER);
	input_->SetFont(history_->GetFont());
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
	input_->Bind(wxEVT_CONTEXT_MENU, &MainFrame::OnInputContextMenu, this);
	portChoice_->Bind(wxEVT_COMBOBOX_DROPDOWN,
		&MainFrame::OnPortDropdown, this);
	portChoice_->Bind(wxEVT_KEY_DOWN, &MainFrame::OnPortKeyDown, this);
	portChoice_->Bind(wxEVT_MOUSEWHEEL, &MainFrame::OnPortMouseWheel, this);
	portChoice_->Bind(wxEVT_COMBOBOX, &MainFrame::OnPortSelected, this);
}

void MainFrame::RefreshPorts() {
	std::wstring selected;
	const int previousSelection = portChoice_->GetSelection();
	if (previousSelection != wxNOT_FOUND &&
		static_cast<std::size_t>(previousSelection) < portNames_.size())
		selected = portNames_[previousSelection];

	const std::vector<PortInfo> ports = SerialPort::EnumeratePorts();
	portNames_.clear();
	portChoice_->Clear();
	int selection = wxNOT_FOUND;
	for (const PortInfo& port : ports) {
		const std::size_t index = portNames_.size();
		portNames_.push_back(port.name);
		portChoice_->Append(wxString(port.displayName));
		if (port.name == selected) selection = static_cast<int>(index);
	}
	if (selection == wxNOT_FOUND && !portNames_.empty()) selection = 0;
	if (selection != wxNOT_FOUND) portChoice_->SetSelection(selection);
}

void MainFrame::RefreshPortsBeforeInteraction() {
	const SerialSessionState state = session_->GetState();
	if (state != SerialSessionState::Disconnected &&
		state != SerialSessionState::Queued) return;

	RefreshPorts();
	UpdateControls();
}

void MainFrame::UpdateControls() {
	const SerialSessionState state = session_->GetState();
	const bool disconnected = state == SerialSessionState::Disconnected;
	const bool queued = state == SerialSessionState::Queued;
	const bool opening = state == SerialSessionState::Opening;
	const bool connected = state == SerialSessionState::Connected;

	portChoice_->Enable(disconnected || queued);
	openButton_->Enable(disconnected && !portNames_.empty() &&
		portChoice_->GetSelection() != wxNOT_FOUND);
	closeButton_->SetLabel(connected ? "Close" : "Cancel");
	closeButton_->Enable(queued || opening || connected);
	input_->Enable(connected);
	sendButton_->Enable(connected && !session_->IsSendInProgress());

	if (connected) {
		SetConnectionStatus(session_->IsSendInProgress()
			? wxString("Sending...")
			: "Connected to " + wxString(session_->ConnectedPort()));
	}
	else if (opening || queued) {
		SetConnectionStatus("Opening port...");
	}
	else {
		SetConnectionStatus("Disconnected");
	}
}

void MainFrame::SetConnectionStatus(const wxString& text) {
	connectionStatus_->SetLabel(text);
	connectionStatus_->SetForegroundColour(text.StartsWith("Connected")
		? CONNECTED_TEXT
		: wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWTEXT));
	connectionStatus_->Refresh();
}

void MainFrame::SendInput() {
	if (session_->GetState() != SerialSessionState::Connected ||
		session_->IsSendInProgress()) return;
	const wxString inputText = input_->GetValue();

	std::vector<unsigned char> bytes;
	bytes.reserve(inputText.size() + 1);
	for (std::size_t index = 0; index < inputText.size(); ++index) {
		const wxUniChar character = inputText[index];
		const std::uint32_t value = character.GetValue();
		if (value > 0x7F) {
			history_->AppendError("Only ASCII characters can be sent.");
			UpdateControls();
			wxBell();
			return;
		}
		bytes.push_back(static_cast<unsigned char>(value));
	}
	bytes.push_back(SerialSettings::TransmitTerminator);

	if (!inputText.empty()) commandHistory_.Add(inputText);
	input_->Clear();
	session_->Send(std::move(bytes));
	UpdateControls();
	input_->SetFocus();
}

void MainFrame::OnOpen(wxCommandEvent&) {
	const int selection = portChoice_->GetSelection();
	if (selection == wxNOT_FOUND ||
		static_cast<std::size_t>(selection) >= portNames_.size()) return;
	session_->Open(portNames_[selection]);
	UpdateControls();
}

void MainFrame::OnClosePort(wxCommandEvent&) {
	session_->CancelOrClose();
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
		input_->ChangeValue(commandHistory_.Previous(input_->GetValue()));
		input_->SetInsertionPointEnd();
		return;
	}
	if (event.GetKeyCode() == WXK_DOWN) {
		input_->ChangeValue(commandHistory_.Next(input_->GetValue()));
		input_->SetInsertionPointEnd();
		return;
	}
	event.Skip();
}

void MainFrame::OnInputContextMenu(wxContextMenuEvent&) {
	ShowInputContextMenu(*input_);
}

void MainFrame::OnPortDropdown(wxCommandEvent& event) {
	RefreshPortsBeforeInteraction();
	event.Skip();
}

void MainFrame::OnPortKeyDown(wxKeyEvent& event) {
	// Read-only combo boxes can change selection without opening their popup,
	// including through arrows, paging keys, Home/End, and type-to-select.
	RefreshPortsBeforeInteraction();
	event.Skip();
}

void MainFrame::OnPortMouseWheel(wxMouseEvent& event) {
	// On Windows the wheel can step through a closed combo box directly.
	RefreshPortsBeforeInteraction();
	event.Skip();
}

void MainFrame::OnPortSelected(wxCommandEvent& event) {
	if (session_->GetState() == SerialSessionState::Queued) {
		const int selection = portChoice_->GetSelection();
		if (selection != wxNOT_FOUND &&
			static_cast<std::size_t>(selection) < portNames_.size())
			session_->UpdateQueuedPort(portNames_[selection]);
	}
	event.Skip();
}

void MainFrame::OnSessionStateChanged(wxThreadEvent& event) {
	if (closing_) return;
	const SerialSessionStateEvent change =
		event.GetPayload<SerialSessionStateEvent>();
	if (!change.historyMessage.empty()) {
		if (change.state == SerialSessionState::Connected)
			history_->ResetStreamBoundaries();
		history_->AppendStatus(wxString(change.historyMessage));
	}
	UpdateControls();
	if (change.state == SerialSessionState::Connected) input_->SetFocus();
}

void MainFrame::OnSessionDataReceived(wxThreadEvent& event) {
	if (closing_) return;
	SerialSessionDataEvent data = event.GetPayload<SerialSessionDataEvent>();
	history_->AppendReceive(data.bytes);
}

void MainFrame::OnSessionBytesSent(wxThreadEvent& event) {
	if (closing_) return;
	SerialSessionDataEvent data = event.GetPayload<SerialSessionDataEvent>();
	history_->AppendTransmit(data.bytes);
	UpdateControls();
	CallAfter([this]() {
		if (!input_->IsEnabled()) return;
		input_->SetFocus();
		input_->Refresh();
		input_->Update();
	});
}

void MainFrame::OnSessionError(wxThreadEvent& event) {
	if (closing_) return;
	const SerialSessionErrorEvent error =
		event.GetPayload<SerialSessionErrorEvent>();
	const wxString message = FormatSerialFailure(error.failure);
	history_->AppendError(message);
	UpdateControls();

	wxString title;
	switch (error.operation) {
	case SerialSessionOperation::Open:
		title = "Unable to open port";
		break;
	case SerialSessionOperation::Write:
		title = "Serial write error";
		break;
	default:
		title = "Serial communication error";
		break;
	}
	wxMessageBox(message, title, wxOK | wxICON_ERROR, this);
}

void MainFrame::OnFrameClose(wxCloseEvent& event) {
	if (closing_) {
		if (event.CanVeto()) event.Veto();
		return;
	}

	closing_ = true;
	portChoice_->Disable();
	openButton_->Disable();
	closeButton_->Disable();
	input_->Disable();
	sendButton_->Disable();
	SetConnectionStatus("Closing...");
	session_->RequestShutdown();

	if (!event.CanVeto()) {
		session_->WaitForShutdown();
		event.Skip();
		return;
	}

	event.Veto();
	shutdownTimer_->StartOnce(3000);
	shutdownThread_ = std::thread([this]() {
		session_->WaitForShutdown();
		wxQueueEvent(this, new wxThreadEvent(EVT_SHUTDOWN_COMPLETE));
	});
}

void MainFrame::OnShutdownDelay(wxTimerEvent&) {
	if (closing_)
		SetConnectionStatus("Still closing serial connection...");
}

void MainFrame::OnShutdownComplete(wxThreadEvent&) {
	shutdownTimer_->Stop();
	if (shutdownThread_.joinable()) shutdownThread_.join();
	Destroy();
}
