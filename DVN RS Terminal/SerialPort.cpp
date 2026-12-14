#include "SerialPort.h"

#include "SerialSettings.h"

#include <SetupAPI.h>
#include <devguid.h>

#include <algorithm>
#include <array>
#include <cwctype>
#include <limits>
#include <map>
#include <utility>

namespace {

std::wstring ToUpper(std::wstring text) {
	std::transform(text.begin(), text.end(), text.begin(),
		[](wchar_t ch) { return static_cast<wchar_t>(std::towupper(ch)); });
	return text;
}

bool IsComPortName(const std::wstring& name) {
	if (name.size() < 4 || ToUpper(name.substr(0, 3)) != L"COM") return false;
	return std::all_of(name.begin() + 3, name.end(),
		[](wchar_t ch) { return std::iswdigit(ch) != 0; });
}

unsigned long PortNumber(const std::wstring& name) {
	wchar_t* end = nullptr;
	const unsigned long value = std::wcstoul(name.c_str() + 3, &end, 10);
	return end != name.c_str() + name.size()
		? std::numeric_limits<unsigned long>::max() : value;
}

std::wstring ReadPortName(HDEVINFO devices, SP_DEVINFO_DATA& device) {
	HKEY key = SetupDiOpenDevRegKey(devices, &device, DICS_FLAG_GLOBAL, 0,
		DIREG_DEV, KEY_QUERY_VALUE);
	if (key == INVALID_HANDLE_VALUE) return {};

	std::array<wchar_t, 256> value{};
	DWORD type = 0;
	DWORD bytes = static_cast<DWORD>(value.size() * sizeof(wchar_t));
	const LSTATUS status = RegQueryValueExW(key, L"PortName", nullptr, &type,
		reinterpret_cast<LPBYTE>(value.data()), &bytes);
	RegCloseKey(key);
	if (status != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ))
		return {};
	return value.data();
}

SerialResult ConfigurePort(HANDLE handle, const std::wstring& portName) {
	DCB dcb{};
	dcb.DCBlength = sizeof(dcb);
	if (!GetCommState(handle, &dcb))
		return SerialResult::Failure(L"Reading settings for " + portName,
			GetLastError());

	dcb.BaudRate = SerialSettings::BaudRate;
	dcb.ByteSize = SerialSettings::DataBits;
	dcb.Parity = NOPARITY;
	dcb.StopBits = ONESTOPBIT;
	dcb.fBinary = TRUE;
	dcb.fParity = FALSE;
	dcb.fOutxCtsFlow = FALSE;
	dcb.fOutxDsrFlow = FALSE;
	dcb.fDtrControl = DTR_CONTROL_DISABLE;
	dcb.fDsrSensitivity = FALSE;
	dcb.fTXContinueOnXoff = TRUE;
	dcb.fOutX = FALSE;
	dcb.fInX = FALSE;
	dcb.fErrorChar = FALSE;
	dcb.fNull = FALSE;
	dcb.fRtsControl = RTS_CONTROL_DISABLE;
	dcb.fAbortOnError = FALSE;

	if (!SetCommState(handle, &dcb))
		return SerialResult::Failure(L"Configuring " + portName, GetLastError());
	if (!SetupComm(handle, 4096, 4096))
		return SerialResult::Failure(L"Allocating buffers for " + portName,
			GetLastError());
	COMMTIMEOUTS timeouts{};
	timeouts.ReadIntervalTimeout =
		SerialSettings::ReadIntervalTimeoutMilliseconds;
	timeouts.ReadTotalTimeoutConstant =
		SerialSettings::ReadTotalTimeoutMilliseconds;
	if (!SetCommTimeouts(handle, &timeouts))
		return SerialResult::Failure(L"Configuring timeouts for " + portName,
			GetLastError());
	if (!PurgeComm(handle, PURGE_RXCLEAR | PURGE_TXCLEAR))
		return SerialResult::Failure(L"Clearing buffers for " + portName,
			GetLastError());
	return SerialResult::Success();
}

} // namespace

SerialResult SerialResult::Success() {
	return {};
}

SerialResult SerialResult::Failure(std::wstring operation, DWORD errorCode) {
	return { false, { std::move(operation), errorCode } };
}

SerialPort::SerialPort(DataCallback onData, ErrorCallback onError)
	: onData_(std::move(onData)), onError_(std::move(onError)) {}

SerialPort::~SerialPort() {
	Close();
}

std::vector<PortInfo> SerialPort::EnumeratePorts() {
	std::map<std::wstring, PortInfo> uniquePorts;
	HDEVINFO devices = SetupDiGetClassDevsW(&GUID_DEVCLASS_PORTS, nullptr, nullptr,
		DIGCF_PRESENT);
	if (devices == INVALID_HANDLE_VALUE) return {};

	for (DWORD index = 0;; ++index) {
		SP_DEVINFO_DATA device{};
		device.cbSize = sizeof(device);
		if (!SetupDiEnumDeviceInfo(devices, index, &device)) {
			if (GetLastError() == ERROR_NO_MORE_ITEMS) break;
			continue;
		}

		std::wstring portName = ReadPortName(devices, device);
		if (!IsComPortName(portName)) continue;
		portName = ToUpper(std::move(portName));
		uniquePorts[portName] = { portName, portName };
	}
	SetupDiDestroyDeviceInfoList(devices);

	std::vector<PortInfo> result;
	result.reserve(uniquePorts.size());
	for (auto& [name, port] : uniquePorts) result.push_back(std::move(port));
	std::sort(result.begin(), result.end(), [](const PortInfo& left,
		const PortInfo& right) {
		const unsigned long leftNumber = PortNumber(left.name);
		const unsigned long rightNumber = PortNumber(right.name);
		return leftNumber == rightNumber
			? left.name < right.name : leftNumber < rightNumber;
	});
	return result;
}

SerialResult SerialPort::Open(const std::wstring& portName,
	const std::atomic_bool& cancelRequested) {
	std::lock_guard lock(lifecycleMutex_);
	if (cancelRequested.load())
		return SerialResult::Failure(L"Opening " + portName,
			ERROR_OPERATION_ABORTED);
	if (handle_ != INVALID_HANDLE_VALUE)
		return SerialResult::Failure(L"Opening " + portName, ERROR_ALREADY_EXISTS);
	if (!IsComPortName(portName))
		return SerialResult::Failure(L"Opening the selected COM port",
			ERROR_INVALID_NAME);

	const std::wstring devicePath = L"\\\\.\\" + portName;
	HANDLE opened = CreateFileW(devicePath.c_str(), GENERIC_READ | GENERIC_WRITE,
		0, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
	if (opened == INVALID_HANDLE_VALUE)
		return SerialResult::Failure(L"Opening " + portName, GetLastError());
	if (cancelRequested.load()) {
		CloseHandle(opened);
		return SerialResult::Failure(L"Opening " + portName,
			ERROR_OPERATION_ABORTED);
	}

	SerialResult configured = ConfigurePort(opened, portName);
	if (!configured.ok) {
		CloseHandle(opened);
		return configured;
	}
	if (cancelRequested.load()) {
		CloseHandle(opened);
		return SerialResult::Failure(L"Opening " + portName,
			ERROR_OPERATION_ABORTED);
	}

	handle_ = opened;
	stopRequested_.store(false);
	try {
		receiver_ = std::thread(&SerialPort::ReadLoop, this);
	}
	catch (...) {
		CloseHandle(handle_);
		handle_ = INVALID_HANDLE_VALUE;
		return SerialResult::Failure(L"Starting the receiver for " + portName,
			ERROR_NOT_ENOUGH_MEMORY);
	}
	return SerialResult::Success();
}

void SerialPort::Close() {
	HANDLE handle = INVALID_HANDLE_VALUE;
	{
		std::lock_guard lock(lifecycleMutex_);
		if (handle_ == INVALID_HANDLE_VALUE) return;
		stopRequested_.store(true);
		handle = handle_;
		CancelIoEx(handle, nullptr);
	}

	if (receiver_.joinable()) receiver_.join();

	std::lock_guard writeLock(writeMutex_);
	std::lock_guard lifecycleLock(lifecycleMutex_);
	if (handle_ == handle) {
		CloseHandle(handle_);
		handle_ = INVALID_HANDLE_VALUE;
	}
}

SerialResult SerialPort::WriteAll(std::span<const unsigned char> data) {
	std::lock_guard writeLock(writeMutex_);
	HANDLE handle = INVALID_HANDLE_VALUE;
	{
		std::lock_guard lifecycleLock(lifecycleMutex_);
		if (handle_ == INVALID_HANDLE_VALUE || stopRequested_.load())
			return SerialResult::Failure(L"Writing to the serial port",
				ERROR_INVALID_HANDLE);
		handle = handle_;
	}

	HANDLE eventHandle = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (!eventHandle)
		return SerialResult::Failure(L"Preparing a serial write", GetLastError());

	std::size_t offset = 0;
	while (offset < data.size()) {
		OVERLAPPED operation{};
		operation.hEvent = eventHandle;
		ResetEvent(eventHandle);
		const DWORD requested = static_cast<DWORD>(std::min<std::size_t>(
			data.size() - offset, std::numeric_limits<DWORD>::max()));
		DWORD written = 0;
		BOOL completed = WriteFile(handle, data.data() + offset, requested,
			&written, &operation);
		if (!completed && GetLastError() == ERROR_IO_PENDING) {
			const DWORD waitResult = WaitForSingleObject(eventHandle,
				SerialSettings::WriteTimeoutMilliseconds);
			if (waitResult == WAIT_TIMEOUT) {
				CancelIoEx(handle, &operation);
				GetOverlappedResult(handle, &operation, &written, TRUE);
				CloseHandle(eventHandle);
				return SerialResult::Failure(L"Writing to the serial port",
					ERROR_TIMEOUT);
			}
			if (waitResult != WAIT_OBJECT_0 ||
				!GetOverlappedResult(handle, &operation, &written, FALSE)) {
				const DWORD error = GetLastError();
				CloseHandle(eventHandle);
				return SerialResult::Failure(L"Writing to the serial port", error);
			}
		}
		else if (!completed) {
			const DWORD error = GetLastError();
			CloseHandle(eventHandle);
			return SerialResult::Failure(L"Writing to the serial port", error);
		}
		if (written == 0) {
			CloseHandle(eventHandle);
			return SerialResult::Failure(L"Writing to the serial port",
				ERROR_WRITE_FAULT);
		}
		offset += written;
	}

	CloseHandle(eventHandle);
	return SerialResult::Success();
}

bool SerialPort::IsOpen() const {
	std::lock_guard lock(lifecycleMutex_);
	return handle_ != INVALID_HANDLE_VALUE;
}

void SerialPort::ReadLoop() {
	HANDLE eventHandle = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	if (!eventHandle) {
		ReportError(L"Preparing the serial receiver", GetLastError());
		return;
	}

	std::array<unsigned char, SerialSettings::ReadBufferSize> buffer{};
	while (!stopRequested_.load()) {
		OVERLAPPED operation{};
		operation.hEvent = eventHandle;
		ResetEvent(eventHandle);
		DWORD bytesRead = 0;
		BOOL completed = ReadFile(handle_, buffer.data(),
			static_cast<DWORD>(buffer.size()), &bytesRead, &operation);
		if (!completed) {
			DWORD error = GetLastError();
			if (error != ERROR_IO_PENDING) {
				if (!stopRequested_.load()) ReportError(L"Reading from the serial port", error);
				break;
			}
			if (WaitForSingleObject(eventHandle, INFINITE) != WAIT_OBJECT_0) {
				error = GetLastError();
				if (!stopRequested_.load()) ReportError(L"Waiting for serial data", error);
				break;
			}
			if (!GetOverlappedResult(handle_, &operation, &bytesRead, FALSE)) {
				error = GetLastError();
				if (!(stopRequested_.load() && error == ERROR_OPERATION_ABORTED))
					ReportError(L"Reading from the serial port", error);
				break;
			}
		}

		if (bytesRead != 0 && !stopRequested_.load())
			onData_(std::vector<unsigned char>(buffer.begin(),
				buffer.begin() + bytesRead));
	}
	CloseHandle(eventHandle);
}

void SerialPort::ReportError(std::wstring operation, DWORD errorCode) {
	if (onError_) onError_({ std::move(operation), errorCode });
}
