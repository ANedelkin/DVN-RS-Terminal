# DVN RS Terminal Implementation Plan

## 1. Goal and scope

Create a small Windows desktop serial terminal for communicating with the
ExD1100-1700 through a user-selected COM port. The application will use C++20,
wxWidgets, Visual Studio 2022, and the native Windows serial-port API.

The first version will provide:

- a dropdown containing the available COM ports;
- an **Open** button and a **Close** button;
- a scrollable communication-history view;
- visually distinct transmitted and received text;
- a single-line command input;
- sending with either Enter or a **Send** button to the input's right;
- connection and communication error reporting;
- correct handling of the serial settings and message boundaries in
  `TERMINAL_SETTINGS.md`.

The application is a general terminal for the configured device. It will not
parse or validate individual ExD1100-1700 commands beyond enforcing ASCII and
the required line ending.

## 2. Confirmed technical decisions

### Toolchain and project layout

Use the same build approach as `../1117-1D3 Programmer`:

- Visual Studio 2022 solution and C++ desktop project;
- C++20 (`<LanguageStandard>stdcpp20</LanguageStandard>`);
- Debug/Release configurations for Win32 and x64;
- wxWidgets include directories:
  - `$(WXWIN5)\include\msvc`
  - `$(WXWIN5)\include`
- wxWidgets library directories:
  - Win32: `$(WXWIN5)\lib\vc_lib`
  - x64: `$(WXWIN5)\lib\vc_x64_lib`
- Windows subsystem and per-monitor DPI awareness;
- wxWidgets' MSVC setup headers and automatic library selection, as used by
  the reference project.

Do not copy or link FTDI D2XX into this project. The terminal must enumerate
and open ordinary Windows COM ports, including non-FTDI adapters.

### Fixed serial configuration

Centralize the following constants in `SerialSettings.h`:

- baud rate: 9600;
- data bits: 8;
- parity: none;
- stop bits: 1;
- hardware/software flow control: none;
- character encoding: ASCII;
- transmit terminator: `CR` (`0x0D`);
- receive terminator: `CR` (`0x0D`);
- embedded `LF` (`0x0A`) is retained as part of multi-line responses and shown
  using the same visible escape notation as other control bytes.

The UI will not expose these values as editable settings in the first version.

### Transport

Use the native Windows API (`CreateFileW`, `DCB`, `ReadFile`, `WriteFile`,
`PurgeComm`, `CancelIoEx`, and `CloseHandle`). Use the canonical
device path `\\.\COMn`, which also supports port numbers above COM9.

Use dedicated worker threads rather than performing serial I/O on the wxWidgets
UI thread. Use cancellable Windows I/O so shutdown does not depend on a device
response. Writes are short and serialized through the transport class. A
two-second transport-level write-completion limit prevents a broken or
non-communicating COM driver from retaining an I/O request indefinitely; this
does not wait for or infer a device response. This preserves the bounded-buffer
and explicit-result style of `ExcitersManager.cpp` while keeping the terminal
UI responsive.

## 3. Proposed source structure

Keep the application deliberately small and recognizable relative to the
programmer project:

```text
DVN RS Terminal.sln
DVN RS Terminal/
  DVN RS Terminal.vcxproj
  DVN RS Terminal.vcxproj.filters
  App.cpp
  CommandHistory.h
  CommandHistory.cpp
  MainFrame.h
  MainFrame.cpp
  SerialPort.h
  SerialPort.cpp
  SerialSession.h
  SerialSession.cpp
  SerialSessionEvents.h
  SerialSessionEvents.cpp
  SerialSettings.h
  Status.h
  Status.cpp
  TerminalHistoryView.h
  TerminalHistoryView.cpp
  ProductInfo.h
  resource.h
  DVN RS Terminal.rc
  Icon.ico                 (optional for the first implementation)
```

Responsibilities:

- `App.cpp`: create and show `MainFrame`, matching the simple `wxApp` startup
  pattern in the programmer.
- `MainFrame`: construct the controls, bind UI/session events, and coordinate
  user actions with the extracted components.
- `CommandHistory`: own command recall, navigation, draft restoration, and the
  bounded history size.
- `TerminalHistoryView`: render colored TX/RX/status/error history and own its
  copy/clear context-menu behavior.
- `SerialPort`: enumerate ports, open/configure/close a port, write complete
  messages, stream received byte chunks, and report data/errors via callbacks.
- `SerialSession`: own the connection state machine, cancellation, stale-event
  filtering, serial-port lifetime, and open/send worker threads.
- `SerialSettings.h`: fixed protocol and buffer constants.
- `SerialSessionEvents`: declare/define typed wx events used to transfer
  session state, sent/received bytes, and errors safely onto the UI thread.
- `Status`: convert transport error codes and Windows error values into concise
  user-facing messages. Follow the programmer's explicit result/status style
  rather than throwing exceptions across UI boundaries.
- `ProductInfo.h`: centralize application name and version metadata.

## 4. UI design

Build the frame with wxWidgets sizers so it resizes cleanly:

```text
+----------------------------------------------------------------+
| Port: [ COM3                  v ] [ Open ] [ Close ]            |
+----------------------------------------------------------------+
|                                                                |
|  communication history (read-only, scrollable, colored)        |
|                                                                |
+----------------------------------------------------------------+
| [ command input                                      ] [ Send ] |
+----------------------------------------------------------------+
| status: Disconnected / Connected to COM3 / error                |
+----------------------------------------------------------------+
```

Recommended controls:

- `wxChoice` for the COM-port dropdown;
- `wxButton` for Open, Close, and Send;
- `wxTextCtrl` with `wxTE_MULTILINE | wxTE_READONLY | wxTE_RICH` for history,
  allowing per-entry text colors while word wrapping and hiding inactive
  scrollbar tracks;
- `wxTextCtrl` with `wxTE_PROCESS_ENTER` for the command input;
- `wxStatusBar` for connection state and non-modal operational feedback.

History presentation:

- transmitted entries use a stable accent color, for example dark blue, and a
  `TX` prefix;
- received entries use a different color, for example dark green, and an `RX`
  prefix;
- status/errors use a neutral or red color and a `STATUS`/`ERROR` prefix;
- special bytes use programming-style escape tokens: `CR` as `\r`, `LF` as
  `\n`, tab as `\t`, NUL as `\0`, and remaining non-printable or non-ASCII byte
  values as uppercase `\xHH`;
- a literal backslash is displayed once as `\`; it is not escaped or given
  special-token coloring and instead keeps the ordinary text style for its
  direction;
- escape tokens are appended as separately styled rich-text spans: transmitted
  tokens use a clear purple such as `#7B2CBF`, while received tokens use a
  readable amber/gold such as `#B36B00` rather than low-contrast bright yellow;
- normal transmitted text remains blue and normal received text remains green,
  so both the direction and the special-byte status remain visible;
- after displaying the colored `\r` token for any transmitted or received CR
  byte, insert a visual line break so the following history content starts on a
  new line;
- append-only updates automatically scroll to the latest entry.

This output syntax intentionally leaves a clean path for a future input escape
parser. In the first version, typed backslashes remain literal input and the
terminal still appends one automatic `CR`; interpreting typed escape sequences
is out of scope until that input feature is explicitly added.

Initial control states:

- disconnected: port selector and Open enabled; Close, input, and Send
  disabled;
- connected: selector and Open disabled; Close, input, and Send enabled;
- while opening/closing: connection controls are temporarily disabled to
  prevent duplicate operations.

The window-close handler must close the serial connection and join the receiver
thread before destroying the frame.

## 5. COM-port enumeration

Implement `SerialPort::EnumeratePorts()` with SetupAPI. Display only the exact
port identifier so driver descriptions, Bluetooth labels, localization, and
non-ASCII separator characters cannot clutter the dropdown. A displayed item
is simply:

```text
COM3
```

Enumeration requirements:

- return only entries with a valid `COMn` name;
- sort naturally by numeric port number (`COM2` before `COM10`), then by name;
- deduplicate entries;
- preserve the currently selected port when refreshing if it still exists;
- refresh when the dropdown is opened and once at application startup;
- show a non-fatal status message if no ports are found.

Keep display text separate from the port name used by `CreateFileW`.

## 6. Serial transport design

### State and ownership

`SerialPort` owns:

- the Windows port `HANDLE`, initialized to `INVALID_HANDLE_VALUE`;
- a `std::jthread` receiver, or a `std::thread` plus an explicit atomic stop
  flag if matching the reference project's older style is preferred;
- a mutex protecting handle lifecycle and writes;
- callbacks for received byte chunks and transport errors.

Copy and move operations should be disabled so the port handle has one clear
owner. The destructor calls `Close()` as a safety net, but `MainFrame` still
closes explicitly.

### Opening

`Open(portName)` will:

1. reject an empty port name or an already-open instance;
2. call `CreateFileW` using `\\.\COMn` and cancellable/overlapped I/O;
3. retrieve and populate `DCB` with 9600, 8 data bits, no parity, one stop bit;
4. explicitly disable CTS/RTS, DSR/DTR, XON/XOFF, and abort-on-error behavior;
5. configure non-time-based read behavior; shutdown is released with
   `CancelIoEx`, not a communication or response timeout;
6. allocate reasonable driver buffers with `SetupComm`;
7. clear stale RX/TX data with `PurgeComm`;
8. start the receiver thread only after configuration succeeds;
9. return a structured result containing success or a status code and captured
   `GetLastError()` value.

If any step fails, close the handle and return to the fully disconnected state.

Opening the port will not automatically send `ping` or `id`; those remain
ordinary user-entered terminal commands.

COM-port opening and configuration are local driver calls and should normally
complete immediately, so the first implementation will not move opening to a
worker thread or turn Close into Cancel. If hardware testing identifies a
driver that can stall during open, promote opening to a cancellable background
operation and enable the Close button as Cancel only while that operation is
active.

### Sending

Both Enter and the Send button call one `MainFrame::SendInput()` path:

1. ignore or reject an empty input consistently;
2. verify that the port is still open;
3. convert the wx string to strict ASCII, reporting unsupported characters
   instead of silently replacing them;
4. append exactly one `CR` byte;
5. run `SerialPort::WriteAll()` on a send worker so a stalled port cannot block
   the wxWidgets event loop;
6. loop until every byte is written, a transport error occurs, Close cancels
   the operation, or the two-second write-completion limit expires, matching
   the reference programmer's full-write check without imposing a response
   timeout;
7. append the transmitted command to history only after a successful write;
8. clear the input and restore focus after success;
9. leave the input intact after failure so it can be retried.

Disable Send only for the duration of the write operation, if needed to prevent
overlapping writes. Do not wait for, infer, or track a corresponding response.
The terminal permits additional sends regardless of received data because it
does not impose a protocol-level data-flow model. The settings file's advice to
send one command at a time remains guidance for the operator, not application
synchronization logic.

### Receiving and display streaming

The receiver thread will repeatedly read a small bounded byte buffer:

1. copy every successfully read byte into an owned event payload;
2. post the chunk to the UI immediately without waiting for `CR`, `LF`, a
   complete response, or a quiet interval;
3. retain `CR` and `LF` in the payload so the history formatter can show them
   as `\r` and `\n`;
4. preserve every received byte and render non-printable/non-ASCII values as
   `\xHH` rather than treating them as UTF-8;
5. continue reading until closure, cancellation, or a transport error.

`TerminalHistoryView` maintains terminal presentation state. It starts an
`RX` history row when received data follows TX/status output and appends
subsequent RX chunks to that row. For either direction, an actual CR displays
its colored `\r` token and then advances the history cursor to a new visual
line. The line break is formatting only; the token remains visible and no byte
is discarded. If TX occurs in the middle of an unterminated RX stream, TX
starts its own row and later RX data starts a new RX row.

The worker must never touch wxWidgets controls. `SerialSession` receives worker
completions on the UI thread and posts typed events with owned payloads to
`MainFrame`; only UI-thread handlers update history and control state.

### Closing and failures

`Close()` will be idempotent:

1. mark the receiver for shutdown;
2. call `CancelIoEx` to release a blocked read;
3. join the receiver thread;
4. close the handle exactly once;
5. clear any presentation-only partial-row state in the frame;
6. notify the frame to restore disconnected UI state.

Unexpected removal, read failure, or fatal write failure follows the same
cleanup path and posts one user-visible error. Avoid repeated error dialogs
from a failing receive loop.

## 7. Event and state flow

Use a small explicit state model in `MainFrame`:

```text
Disconnected -> Opening -> Connected -> Closing -> Disconnected
                                  |
                                  +-> Error -> Disconnected
```

Do not add a pending-response state. UI event handlers request operations and
transport callbacks post received data or failures independently. Centralize
all widget enable/disable logic in `UpdateControls()` so every connection-state
transition produces a consistent interface.

The essential event bindings are:

- Open button -> validate selection and open port;
- Close button -> close port;
- Send button -> `SendInput()`;
- input `wxEVT_TEXT_ENTER` -> `SendInput()`;
- port-dropdown open -> refresh available ports;
- custom receive event -> append RX history;
- custom transport-error event -> append error and transition safely;
- frame close -> close/join, then allow destruction.

## 8. Error handling

Define concise status categories similar to the reference programmer:

- invalid port selection;
- port not found or already in use;
- configuration failure;
- connection lost;
- write failure or incomplete write;
- read failure;
- unsupported non-ASCII input;

Capture the Windows error code at the failing API call and format its system
message. Show connection-opening failures in a modal message box because the
requested action failed immediately. Report runtime communication errors in
the history and status bar, using a dialog only when the connection is lost.

## 9. Implementation phases

### Phase 1 — solution and application shell

- Create the solution/project and four build configurations.
- Reproduce the reference wxWidgets include/library configuration.
- Add `ProductInfo`, `App`, an empty `MainFrame`, resources, and filters.
- Build Debug x64 and Debug Win32 to prove wxWidgets imports correctly.

### Phase 2 — serial transport

- Add fixed settings and structured status results.
- Implement enumeration and natural sorting.
- Implement RAII handle ownership, open/configure, full writes, streaming reads,
  cancellation, and close.
- Unit-test pure helpers such as COM-name sorting, strict ASCII conversion, and
  byte-to-escape formatting independently from physical hardware where
  practical.

### Phase 3 — terminal UI

- Create the connection row, history area, input row, and status bar.
- Bind Open/Close/Send/Enter actions.
- Add direction colors, separately colored escape tokens, and automatic
  scrolling to history output.
- Add centralized connection-state UI updates.

### Phase 4 — thread/event integration

- Post RX byte chunks and errors to the UI thread.
- Verify safe close during idle reads, partial responses, and active traffic.
- Verify unplug/replug behavior and that errors appear only once.

### Phase 5 — verification and polish

- Build Debug and Release for both Win32 and x64.
- Run static/compiler warnings and correct new warnings.
- Test DPI scaling, resizing, focus behavior, and keyboard-only operation.
- Document how to set `WXWIN5`, build, and run the terminal in `README.md`.

## 10. Verification checklist

### Without a device

- Application starts with an empty-port state without crashing.
- COM ports are listed and naturally sorted.
- Opening a missing or busy port returns a useful error.
- Controls match the current state at every transition.
- Enter and Send share the same code path.
- Non-ASCII input is rejected visibly.
- Closing the window never leaves a receiver thread running.

Use a paired virtual COM-port tool, if available, to verify:

- transmitted data is exactly `message + 0x0D`, never implicit `LF`;
- partial reads are displayed promptly and in byte order;
- `line 1 LF line 2 CR` is displayed as `line 1\nline 2\r`, with `\n` and `\r`
  in the received-token amber/gold color and the cursor on the following visual
  line after `\r`;
- multiple `CR`-terminated messages in one read show every byte and create the
  correct visual row breaks;
- unterminated received data remains visible, does not freeze the UI, and does
  not prevent further transmission;
- connection closure and simulated cable removal are handled safely.

### With the ExD1100-1700

1. Select the adapter's COM port and open it.
2. Send `ping`; verify TX shows `ping\r` and RX shows `pong\r`, each `\r` uses
   its direction-specific special-byte color, and each advances to a new visual
   line.
3. Send `id`; verify the response is `1117-1D3\r`.
4. Exercise a command with a multi-line response and verify embedded LF is
   shown as a colored `\n` token.
5. Verify commands remain case-sensitive and no local character conversion
   changes their bytes.
6. Close and reopen the connection repeatedly.
7. Disconnect the adapter while connected and verify clean recovery.

## 11. Completion criteria

The first implementation is complete when all four Visual Studio
configurations build, the UI provides every requested control, ordinary Windows
COM ports can be selected and opened, TX/RX history is distinctly colored,
special-byte escape tokens have direction-specific colors, Enter and Send
transmit strict ASCII plus one `CR`, receiving never gates sending, incoming
bytes are displayed without waiting for a terminator, and the `ping`/`id`
hardware tests produce the responses documented in `TERMINAL_SETTINGS.md`.
