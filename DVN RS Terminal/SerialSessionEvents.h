#pragma once

#include "SerialPort.h"

#include <wx/event.h>

#include <string>
#include <vector>

enum class SerialSessionState {
	Disconnected,
	Queued,
	Opening,
	Connected,
	Closing
};

enum class SerialSessionOperation {
	Open,
	Communication,
	Write
};

struct SerialSessionStateEvent {
	SerialSessionState state = SerialSessionState::Disconnected;
	std::wstring connectedPort;
	std::wstring historyMessage;
	bool sendInProgress = false;
};

struct SerialSessionDataEvent {
	std::vector<unsigned char> bytes;
};

struct SerialSessionErrorEvent {
	SerialSessionOperation operation = SerialSessionOperation::Communication;
	SerialFailure failure;
};

wxDECLARE_EVENT(EVT_SERIAL_SESSION_STATE_CHANGED, wxThreadEvent);
wxDECLARE_EVENT(EVT_SERIAL_SESSION_DATA_RECEIVED, wxThreadEvent);
wxDECLARE_EVENT(EVT_SERIAL_SESSION_BYTES_SENT, wxThreadEvent);
wxDECLARE_EVENT(EVT_SERIAL_SESSION_ERROR, wxThreadEvent);
