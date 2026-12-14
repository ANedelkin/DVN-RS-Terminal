#include "Status.h"

#include "SerialPort.h"

#include <Windows.h>

wxString FormatSerialFailure(const SerialFailure& failure) {
	switch (failure.errorCode) {
	case ERROR_ACCESS_DENIED:
		return "Access was denied";
	case ERROR_FILE_NOT_FOUND:
	case ERROR_PATH_NOT_FOUND:
		return "The selected port was not found";
	case ERROR_SHARING_VIOLATION:
	case ERROR_LOCK_VIOLATION:
	case ERROR_BUSY:
	case ERROR_ALREADY_EXISTS:
		return "The selected port is already in use";
	case ERROR_INVALID_NAME:
		return "The selected port name is invalid";
	case ERROR_OPERATION_ABORTED:
		if (failure.operation.starts_with(L"Opening"))
			return "The operation was cancelled";
		return "The serial device was disconnected";
	case ERROR_DEVICE_NOT_CONNECTED:
		return "The serial device is not connected";
	case ERROR_INVALID_HANDLE:
		return "The serial connection is no longer available";
	case ERROR_NOT_ENOUGH_MEMORY:
	case ERROR_OUTOFMEMORY:
		return "There is not enough memory to complete the operation";
	case ERROR_READ_FAULT:
		return "The read operation failed";
	case ERROR_WRITE_FAULT:
		return "The write operation failed";
	default:
		break;
	}

	if (failure.errorCode == ERROR_TIMEOUT ||
		failure.errorCode == ERROR_SEM_TIMEOUT) {
		if (failure.operation.starts_with(L"Opening"))
			return "Opening connection to port timed out";
		return "Send operation timed out";
	}

	LPWSTR systemText = nullptr;
	const DWORD length = FormatMessageW(
		FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
		FORMAT_MESSAGE_IGNORE_INSERTS,
		nullptr, failure.errorCode, 0,
		reinterpret_cast<LPWSTR>(&systemText), 0, nullptr);

	wxString message;
	if (length != 0 && systemText) {
		message = wxString(systemText, length);
		message.Trim(true).Trim(false);
		LocalFree(systemText);
	}
	else {
		message = "An unknown error occurred";
	}

	return message;
}
