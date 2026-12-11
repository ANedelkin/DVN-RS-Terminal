#pragma once

#include "SerialPort.h"

#include <wx/frame.h>
#include <wx/string.h>

#include <cstddef>
#include <thread>
#include <vector>

class wxButton;
class wxCloseEvent;
class wxComboBox;
class wxCommandEvent;
class wxKeyEvent;
class wxStaticText;
class wxTextCtrl;
class wxThreadEvent;

class MainFrame : public wxFrame {
public:
	MainFrame();
	~MainFrame() override;

private:
	enum class ConnectionState {
		Disconnected,
		Opening,
		Connected,
		Closing
	};

	enum class Direction {
		None,
		Transmit,
		Receive
	};

	void BuildInterface();
	void RefreshPorts();
	void UpdateControls();
	void SetConnectionStatus(const wxString& text, bool error = false);
	void SendInput();
	void AddCommandToHistory(const wxString& command);
	void NavigateCommandHistory(int direction);
	void QueueSerialData(std::vector<unsigned char> data);
	void QueueSerialError(SerialFailure failure);
	void AppendBytes(Direction direction,
		const std::vector<unsigned char>& bytes);
	void AppendStatus(const wxString& text, bool error = false);
	void StartHistoryRow(Direction direction);
	void AppendStyled(const wxString& text, const wxColour& colour);

	void OnOpen(wxCommandEvent& event);
	void OnClosePort(wxCommandEvent& event);
	void OnSend(wxCommandEvent& event);
	void OnInputEnter(wxCommandEvent& event);
	void OnInputKeyDown(wxKeyEvent& event);
	void OnPortDropdown(wxCommandEvent& event);
	void OnSerialData(wxThreadEvent& event);
	void OnSerialError(wxThreadEvent& event);
	void OnSerialWriteComplete(wxThreadEvent& event);
	void OnFrameClose(wxCloseEvent& event);

	wxComboBox* portChoice_ = nullptr;
	wxButton* openButton_ = nullptr;
	wxButton* closeButton_ = nullptr;
	wxStaticText* connectionStatus_ = nullptr;
	wxTextCtrl* history_ = nullptr;
	wxTextCtrl* input_ = nullptr;
	wxButton* sendButton_ = nullptr;
	std::vector<PortInfo> ports_;
	ConnectionState state_ = ConnectionState::Disconnected;
	Direction currentDirection_ = Direction::None;
	bool atLineStart_ = true;
	bool shuttingDown_ = false;
	bool sendInProgress_ = false;
	std::vector<wxString> commandHistory_;
	std::size_t historyIndex_ = 0;
	wxString historyDraft_;
	wxString connectedPort_;
	SerialPort serialPort_;
	std::thread sendThread_;
};
