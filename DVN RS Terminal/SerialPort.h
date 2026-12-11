#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

struct SerialFailure {
	std::wstring operation;
	DWORD errorCode = ERROR_SUCCESS;
};

struct SerialResult {
	bool ok = true;
	SerialFailure failure;

	static SerialResult Success();
	static SerialResult Failure(std::wstring operation, DWORD errorCode);
};

struct PortInfo {
	std::wstring name;
	std::wstring displayName;
};

class SerialPort {
public:
	using DataCallback = std::function<void(std::vector<unsigned char>)>;
	using ErrorCallback = std::function<void(SerialFailure)>;

	SerialPort(DataCallback onData, ErrorCallback onError);
	~SerialPort();

	SerialPort(const SerialPort&) = delete;
	SerialPort& operator=(const SerialPort&) = delete;
	SerialPort(SerialPort&&) = delete;
	SerialPort& operator=(SerialPort&&) = delete;

	static std::vector<PortInfo> EnumeratePorts();

	SerialResult Open(const std::wstring& portName,
		const std::atomic_bool& cancelRequested);
	void Close();
	SerialResult WriteAll(std::span<const unsigned char> data);
	bool IsOpen() const;

private:
	void ReadLoop();
	void ReportError(std::wstring operation, DWORD errorCode);

	DataCallback onData_;
	ErrorCallback onError_;
	mutable std::mutex lifecycleMutex_;
	std::mutex writeMutex_;
	HANDLE handle_ = INVALID_HANDLE_VALUE;
	std::thread receiver_;
	std::atomic_bool stopRequested_ = false;
};
