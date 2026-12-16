#pragma once

#include "CommandHistory.h"

#include <wx/frame.h>
#include <wx/string.h>

#include <memory>
#include <string>
#include <thread>
#include <vector>

class SerialSession;
class TerminalHistoryView;
class wxButton;
class wxCloseEvent;
class wxComboBox;
class wxCommandEvent;
class wxContextMenuEvent;
class wxKeyEvent;
class wxMouseEvent;
class wxStaticText;
class wxTextCtrl;
class wxThreadEvent;
class wxTimer;
class wxTimerEvent;

class MainFrame : public wxFrame {
public:
	MainFrame();
	~MainFrame() override;

private:
	void BuildInterface();
	void RefreshPorts();
	void RefreshPortsBeforeInteraction();
	void UpdateControls();
	void SetConnectionStatus(const wxString& text);
	void SendInput();

	void OnOpen(wxCommandEvent& event);
	void OnClosePort(wxCommandEvent& event);
	void OnSend(wxCommandEvent& event);
	void OnInputEnter(wxCommandEvent& event);
	void OnInputKeyDown(wxKeyEvent& event);
	void OnInputContextMenu(wxContextMenuEvent& event);
	void OnPortDropdown(wxCommandEvent& event);
	void OnPortKeyDown(wxKeyEvent& event);
	void OnPortMouseWheel(wxMouseEvent& event);
	void OnPortSelected(wxCommandEvent& event);
	void OnSessionStateChanged(wxThreadEvent& event);
	void OnSessionDataReceived(wxThreadEvent& event);
	void OnSessionBytesSent(wxThreadEvent& event);
	void OnSessionError(wxThreadEvent& event);
	void OnFrameClose(wxCloseEvent& event);
	void OnShutdownDelay(wxTimerEvent& event);
	void OnShutdownComplete(wxThreadEvent& event);

	wxComboBox* portChoice_ = nullptr;
	wxButton* openButton_ = nullptr;
	wxButton* closeButton_ = nullptr;
	wxStaticText* connectionStatus_ = nullptr;
	TerminalHistoryView* history_ = nullptr;
	wxTextCtrl* input_ = nullptr;
	wxButton* sendButton_ = nullptr;
	std::vector<std::wstring> portNames_;
	CommandHistory commandHistory_;
	std::unique_ptr<SerialSession> session_;
	std::unique_ptr<wxTimer> shutdownTimer_;
	std::thread shutdownThread_;
	bool closing_ = false;
};
