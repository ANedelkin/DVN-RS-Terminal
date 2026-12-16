#include "SerialSession.h"

#include <utility>

wxDECLARE_EVENT(EVT_SESSION_OPEN_COMPLETE, wxThreadEvent);
wxDECLARE_EVENT(EVT_SESSION_WRITE_COMPLETE, wxThreadEvent);
wxDECLARE_EVENT(EVT_SESSION_DATA, wxThreadEvent);
wxDECLARE_EVENT(EVT_SESSION_ERROR, wxThreadEvent);

wxDEFINE_EVENT(EVT_SESSION_OPEN_COMPLETE, wxThreadEvent);
wxDEFINE_EVENT(EVT_SESSION_WRITE_COMPLETE, wxThreadEvent);
wxDEFINE_EVENT(EVT_SESSION_DATA, wxThreadEvent);
wxDEFINE_EVENT(EVT_SESSION_ERROR, wxThreadEvent);

struct SerialSession::OpenCompletion {
	std::uint64_t connectionId = 0;
	std::wstring portName;
	std::shared_ptr<SerialPort> port;
	SerialResult result;
};

struct SerialSession::WriteCompletion {
	std::uint64_t connectionId = 0;
	std::vector<unsigned char> bytes;
	SerialResult result;
};

struct SerialSession::DataCompletion {
	std::uint64_t connectionId = 0;
	std::vector<unsigned char> bytes;
};

struct SerialSession::ErrorCompletion {
	std::uint64_t connectionId = 0;
	SerialFailure failure;
};

SerialSession::SerialSession(wxEvtHandler& eventTarget)
	: eventTarget_(&eventTarget) {
	Bind(EVT_SESSION_OPEN_COMPLETE, &SerialSession::OnOpenComplete, this);
	Bind(EVT_SESSION_WRITE_COMPLETE, &SerialSession::OnWriteComplete, this);
	Bind(EVT_SESSION_DATA, &SerialSession::OnData, this);
	Bind(EVT_SESSION_ERROR, &SerialSession::OnError, this);
}

SerialSession::~SerialSession() {
	Shutdown();
}

void SerialSession::Open(std::wstring portName) {
	if (shuttingDown_) return;
	if (cleanupOpenId_ != 0) {
		queuedOpen_ = true;
		queuedPortName_ = std::move(portName);
		state_ = SerialSessionState::Queued;
		PostStateChanged();
		return;
	}
	if (state_ != SerialSessionState::Disconnected) return;
	StartOpen(std::move(portName));
}

void SerialSession::UpdateQueuedPort(std::wstring portName) {
	if (state_ == SerialSessionState::Queued)
		queuedPortName_ = std::move(portName);
}

void SerialSession::CancelOrClose() {
	if (shuttingDown_) return;
	if (state_ == SerialSessionState::Queued) {
		queuedOpen_ = false;
		queuedPortName_.clear();
		state_ = SerialSessionState::Disconnected;
		PostStateChanged(L"Connection attempt cancelled");
		return;
	}
	if (state_ == SerialSessionState::Opening) {
		activeOpenCancelled_->store(true);
		if (openThread_.joinable())
			CancelSynchronousIo(openThread_.native_handle());
		cleanupOpenId_ = activeOpenId_;
		activeOpenId_ = 0;
		activeOpenCancelled_.reset();
		state_ = SerialSessionState::Disconnected;
		connectedPort_.clear();
		PostStateChanged(L"Connection attempt cancelled");
		return;
	}
	if (state_ != SerialSessionState::Connected) return;

	state_ = SerialSessionState::Closing;
	PostStateChanged();
	FinishDisconnect();
	PostStateChanged(L"Disconnected");
}

void SerialSession::Send(std::vector<unsigned char> bytes) {
	if (shuttingDown_ || state_ != SerialSessionState::Connected ||
		sendInProgress_ || bytes.empty()) return;
	if (sendThread_.joinable()) sendThread_.join();

	sendInProgress_ = true;
	PostStateChanged();
	const auto port = serialPort_;
	const std::uint64_t connectionId = activeConnectionId_;
	sendThread_ = std::thread([this, port, connectionId,
		bytes = std::move(bytes)]() mutable {
		SerialResult result = port->WriteAll(bytes);
		auto* event = new wxThreadEvent(EVT_SESSION_WRITE_COMPLETE);
		event->SetPayload(WriteCompletion{ connectionId, std::move(bytes),
			std::move(result) });
		wxQueueEvent(this, event);
	});
}

void SerialSession::RequestShutdown() {
	if (shuttingDown_) return;
	shuttingDown_ = true;
	SetEvtHandlerEnabled(false);
	queuedOpen_ = false;
	queuedPortName_.clear();
	if (activeOpenCancelled_) activeOpenCancelled_->store(true);
	if (openThread_.joinable()) CancelSynchronousIo(openThread_.native_handle());
	state_ = SerialSessionState::Closing;
}

void SerialSession::WaitForShutdown() {
	if (!shuttingDown_) RequestShutdown();
	if (serialPort_) serialPort_->Close();
	if (openThread_.joinable()) openThread_.join();
	if (sendThread_.joinable()) sendThread_.join();
	serialPort_.reset();
	sendInProgress_ = false;
}

void SerialSession::Shutdown() {
	RequestShutdown();
	WaitForShutdown();
}

SerialSessionState SerialSession::GetState() const {
	return state_;
}

bool SerialSession::IsSendInProgress() const {
	return sendInProgress_;
}

const std::wstring& SerialSession::ConnectedPort() const {
	return connectedPort_;
}

void SerialSession::StartOpen(std::wstring portName) {
	const std::uint64_t connectionId = nextConnectionId_++;
	auto cancelled = std::make_shared<std::atomic_bool>(false);
	auto port = std::make_shared<SerialPort>(
		[this, connectionId](std::vector<unsigned char> data) {
			QueueData(connectionId, std::move(data));
		},
		[this, connectionId](SerialFailure failure) {
			QueueError(connectionId, std::move(failure));
		});
	state_ = SerialSessionState::Opening;
	activeOpenId_ = connectionId;
	activeOpenCancelled_ = cancelled;
	PostStateChanged();
	openThread_ = std::thread([this, connectionId, portName = std::move(portName),
		port, cancelled]() mutable {
		SerialResult result = port->Open(portName, *cancelled);
		if (result.ok && cancelled->load()) port->Close();
		auto* event = new wxThreadEvent(EVT_SESSION_OPEN_COMPLETE);
		event->SetPayload(OpenCompletion{ connectionId, std::move(portName), port,
			std::move(result) });
		wxQueueEvent(this, event);
	});
}

void SerialSession::QueueData(std::uint64_t connectionId,
	std::vector<unsigned char> data) {
	auto* event = new wxThreadEvent(EVT_SESSION_DATA);
	event->SetPayload(DataCompletion{ connectionId, std::move(data) });
	wxQueueEvent(this, event);
}

void SerialSession::QueueError(std::uint64_t connectionId,
	SerialFailure failure) {
	auto* event = new wxThreadEvent(EVT_SESSION_ERROR);
	event->SetPayload(ErrorCompletion{ connectionId, std::move(failure) });
	wxQueueEvent(this, event);
}

void SerialSession::PostStateChanged(std::wstring historyMessage) {
	if (shuttingDown_) return;
	auto* event = new wxThreadEvent(EVT_SERIAL_SESSION_STATE_CHANGED);
	event->SetPayload(SerialSessionStateEvent{ state_, connectedPort_,
		std::move(historyMessage), sendInProgress_ });
	wxQueueEvent(eventTarget_, event);
}

void SerialSession::PostError(SerialSessionOperation operation,
	SerialFailure failure) {
	if (shuttingDown_) return;
	auto* event = new wxThreadEvent(EVT_SERIAL_SESSION_ERROR);
	event->SetPayload(SerialSessionErrorEvent{ operation, std::move(failure) });
	wxQueueEvent(eventTarget_, event);
}

void SerialSession::FinishDisconnect() {
	if (serialPort_) serialPort_->Close();
	if (sendThread_.joinable()) sendThread_.join();
	sendInProgress_ = false;
	serialPort_.reset();
	activeConnectionId_ = 0;
	state_ = SerialSessionState::Disconnected;
	connectedPort_.clear();
}

void SerialSession::OnOpenComplete(wxThreadEvent& event) {
	OpenCompletion completion = event.GetPayload<OpenCompletion>();
	if (openThread_.joinable()) openThread_.join();
	if (shuttingDown_) return;
	if (completion.connectionId == cleanupOpenId_) {
		cleanupOpenId_ = 0;
		if (queuedOpen_) {
			std::wstring portName = std::move(queuedPortName_);
			queuedOpen_ = false;
			queuedPortName_.clear();
			StartOpen(std::move(portName));
		}
		else {
			PostStateChanged();
		}
		return;
	}
	if (completion.connectionId != activeOpenId_) return;
	activeOpenId_ = 0;
	activeOpenCancelled_.reset();

	if (!completion.result.ok) {
		state_ = SerialSessionState::Disconnected;
		connectedPort_.clear();
		PostError(SerialSessionOperation::Open,
			std::move(completion.result.failure));
		PostStateChanged();
		return;
	}

	state_ = SerialSessionState::Connected;
	serialPort_ = std::move(completion.port);
	activeConnectionId_ = completion.connectionId;
	connectedPort_ = std::move(completion.portName);
	PostStateChanged(L"Connected to " + connectedPort_);
}

void SerialSession::OnWriteComplete(wxThreadEvent& event) {
	if (sendThread_.joinable()) sendThread_.join();
	sendInProgress_ = false;
	WriteCompletion completion = event.GetPayload<WriteCompletion>();
	if (shuttingDown_ || state_ != SerialSessionState::Connected ||
		completion.connectionId != activeConnectionId_) return;
	if (!completion.result.ok) {
		PostError(SerialSessionOperation::Write,
			std::move(completion.result.failure));
		state_ = SerialSessionState::Closing;
		FinishDisconnect();
		PostStateChanged();
		return;
	}

	auto* sentEvent = new wxThreadEvent(EVT_SERIAL_SESSION_BYTES_SENT);
	sentEvent->SetPayload(SerialSessionDataEvent{ std::move(completion.bytes) });
	wxQueueEvent(eventTarget_, sentEvent);
	PostStateChanged();
}

void SerialSession::OnData(wxThreadEvent& event) {
	DataCompletion completion = event.GetPayload<DataCompletion>();
	if (shuttingDown_ || state_ != SerialSessionState::Connected ||
		completion.connectionId != activeConnectionId_) return;
	auto* dataEvent = new wxThreadEvent(EVT_SERIAL_SESSION_DATA_RECEIVED);
	dataEvent->SetPayload(SerialSessionDataEvent{ std::move(completion.bytes) });
	wxQueueEvent(eventTarget_, dataEvent);
}

void SerialSession::OnError(wxThreadEvent& event) {
	ErrorCompletion completion = event.GetPayload<ErrorCompletion>();
	if (shuttingDown_ || state_ == SerialSessionState::Closing ||
		state_ == SerialSessionState::Disconnected ||
		completion.connectionId != activeConnectionId_) return;
	PostError(SerialSessionOperation::Communication,
		std::move(completion.failure));
	state_ = SerialSessionState::Closing;
	FinishDisconnect();
	PostStateChanged();
}
