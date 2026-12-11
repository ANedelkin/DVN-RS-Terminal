# DVN RS Terminal

A small Windows wxWidgets serial terminal for the ExD1100-1700. Serial settings
are fixed to ASCII, 9600 baud, 8 data bits, no parity, one stop bit, no flow
control, and an automatically appended carriage return on transmit.

## Build

1. Install Visual Studio 2022 with the Desktop development with C++ workload.
2. Set `WXWIN5` to the wxWidgets 3.2 installation directory, matching the
   `1117-1D3 Programmer` setup.
3. Open `DVN RS Terminal.sln`.
4. Build Debug or Release for x86 or x64. The x86 solution configuration maps
   to the project's Win32 platform, matching `1117-1D3 Programmer`.

The application uses the native Windows COM-port API and does not require the
FTDI D2XX library.
