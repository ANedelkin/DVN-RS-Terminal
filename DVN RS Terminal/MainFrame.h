#pragma once

#include "SerialPort.h"

#include <wx/frame.h>
#include <wx/string.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

class wxButton;
class wxCloseEvent;
class wxComboBox;
class wxCommandEvent;
class wxContextMenuEvent;
class wxKeyEvent;
class wxMenu;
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
		Queued,
		Opening,
		Connected,
		Closing
	};

	enum class HistoryType {
		None,
		Transmit,
		Receive,
		Status,
		Error
	};

	void BuildInterface();
	void RefreshPorts();
	void StartOpen(const std::wstring& portName);
	void UpdateControls();
	void SetConnectionStatus(const wxString& text);
	void SendInput();
	void AddCommandToHistory(const wxString& command);
	void NavigateCommandHistory(int direction);
	void QueueSerialData(std::uint64_t connectionId,
		std::vector<unsigned char> data);
	void QueueSerialError(std::uint64_t connectionId,
		SerialFailure failure);
	void AppendBytes(HistoryType type,
		const std::vector<unsigned char>& bytes);
	void AppendStatus(const wxString& text, bool error = false);
	void StartHistoryRow(HistoryType type);
	void AppendStyled(const wxString& text, const wxColour& colour,
		bool bold = false);

	void OnOpen(wxCommandEvent& event);
	void OnClosePort(wxCommandEvent& event);
	void OnSend(wxCommandEvent& event);
	void OnInputEnter(wxCommandEvent& event);
	void OnInputKeyDown(wxKeyEvent& event);
	void OnHistoryKeyDown(wxKeyEvent& event);
	void OnHistoryContextMenu(wxContextMenuEvent& event);
	void OnHistoryCopySelected(wxCommandEvent& event);
	void OnHistoryCopyAll(wxCommandEvent& event);
	void OnHistoryClear(wxCommandEvent& event);
	void OnPortDropdown(wxCommandEvent& event);
	void OnPortSelected(wxCommandEvent& event);
	void OnSerialData(wxThreadEvent& event);
	void OnSerialError(wxThreadEvent& event);
	void OnSerialOpenComplete(wxThreadEvent& event);
	void OnSerialWriteComplete(wxThreadEvent& event);
	void OnFrameClose(wxCloseEvent& event);

	wxComboBox* portChoice_ = nullptr;
	wxButton* openButton_ = nullptr;
	wxButton* closeButton_ = nullptr;
	wxStaticText* connectionStatus_ = nullptr;
	wxTextCtrl* history_ = nullptr;
	std::unique_ptr<wxMenu> historyMenu_;
	wxTextCtrl* input_ = nullptr;
	wxButton* sendButton_ = nullptr;
	std::vector<PortInfo> ports_;
	ConnectionState state_ = ConnectionState::Disconnected;
	HistoryType currentHistoryType_ = HistoryType::None;
	bool atLineStart_ = true;
	bool transmitEndedWithCarriageReturn_ = false;
	bool receiveEndedWithCarriageReturn_ = false;
	bool shuttingDown_ = false;
	bool sendInProgress_ = false;
	std::uint64_t nextConnectionId_ = 1;
	std::uint64_t activeOpenId_ = 0;
	std::uint64_t cleanupOpenId_ = 0;
	std::uint64_t activeConnectionId_ = 0;
	std::shared_ptr<std::atomic_bool> activeOpenCancelled_;
	bool queuedOpen_ = false;
	std::wstring queuedPortName_;
	std::vector<wxString> commandHistory_;
	std::size_t historyIndex_ = 0;
	wxString historyDraft_;
	wxString connectedPort_;
	std::shared_ptr<SerialPort> serialPort_;
	std::vector<std::thread> openThreads_;
	std::thread sendThread_;
};
