#include "Status.h"

#include "SerialPort.h"

#include <Windows.h>

wxString FormatSerialFailure(const SerialFailure& failure) {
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
		message = "Unknown Windows error";
	}

	return wxString::Format("%s failed (error %lu: %s)",
		wxString(failure.operation),
		static_cast<unsigned long>(failure.errorCode), message);
}
