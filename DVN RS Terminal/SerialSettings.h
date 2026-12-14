#pragma once

#include <cstddef>

namespace SerialSettings {
inline constexpr unsigned long BaudRate = 9600;
inline constexpr unsigned char DataBits = 8;
inline constexpr unsigned char TransmitTerminator = 0x0D;
inline constexpr std::size_t ReadBufferSize = 256;
inline constexpr unsigned long ReadIntervalTimeoutMilliseconds = 20;
inline constexpr unsigned long ReadTotalTimeoutMilliseconds = 1000;
inline constexpr unsigned long WriteTimeoutMilliseconds = 2000;
}
