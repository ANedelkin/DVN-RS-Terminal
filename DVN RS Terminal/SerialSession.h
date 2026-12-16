#pragma once

#include "SerialSessionEvents.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

class SerialSession final : public wxEvtHandler {
public:
	explicit SerialSession(wxEvtHandler& eventTarget);
	~SerialSession() override;

	SerialSession(const SerialSession&) = delete;
	SerialSession& operator=(const SerialSession&) = delete;

	void Open(std::wstring portName);
	void UpdateQueuedPort(std::wstring portName);
	void CancelOrClose();
	void Send(std::vector<unsigned char> bytes);
	void RequestShutdown();
	void WaitForShutdown();
	void Shutdown();

	SerialSessionState GetState() const;
	bool IsSendInProgress() const;
	const std::wstring& ConnectedPort() const;

private:
	struct OpenCompletion;
	struct WriteCompletion;
	struct DataCompletion;
	struct ErrorCompletion;

	void StartOpen(std::wstring portName);
	void QueueData(std::uint64_t connectionId,
		std::vector<unsigned char> data);
	void QueueError(std::uint64_t connectionId, SerialFailure failure);
	void PostStateChanged(std::wstring historyMessage = {});
	void PostError(SerialSessionOperation operation, SerialFailure failure);
	void FinishDisconnect();

	void OnOpenComplete(wxThreadEvent& event);
	void OnWriteComplete(wxThreadEvent& event);
	void OnData(wxThreadEvent& event);
	void OnError(wxThreadEvent& event);

	wxEvtHandler* eventTarget_;
	SerialSessionState state_ = SerialSessionState::Disconnected;
	bool shuttingDown_ = false;
	bool sendInProgress_ = false;
	std::uint64_t nextConnectionId_ = 1;
	std::uint64_t activeOpenId_ = 0;
	std::uint64_t cleanupOpenId_ = 0;
	std::uint64_t activeConnectionId_ = 0;
	std::shared_ptr<std::atomic_bool> activeOpenCancelled_;
	bool queuedOpen_ = false;
	std::wstring queuedPortName_;
	std::wstring connectedPort_;
	std::shared_ptr<SerialPort> serialPort_;
	std::thread openThread_;
	std::thread sendThread_;
};
