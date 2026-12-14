# MainFrame Split Implementation Plan

## 1. Target and objective

There is no `main.c` in the current project. The oversized, multipurpose file is
`DVN RS Terminal/MainFrame.cpp` (currently about 640 lines), so this plan treats
`MainFrame.cpp` and its matching header as the refactoring target.

The objective is to leave `MainFrame` as a thin wxWidgets coordinator that:

- creates the top-level window and controls;
- translates user actions into calls on application components;
- renders connection-state changes in the controls; and
- owns component lifetimes and shutdown order.

It should no longer implement command-history state, terminal-log formatting,
or serial connection/thread lifecycle. The refactor must preserve behavior and
the existing fixed serial protocol.

## 2. Current responsibilities and pressure points

`MainFrame` currently combines five responsibilities:

| Responsibility | Current code | Main state involved |
| --- | --- | --- |
| Window construction and bindings | `BuildInterface`, constructor | widget pointers |
| Command entry and recall | `SendInput`, `AddCommandToHistory`, `NavigateCommandHistory` | `commandHistory_`, `historyIndex_`, `historyDraft_` |
| Terminal-log presentation | `AppendBytes`, `AppendStatus`, `StartHistoryRow`, `AppendStyled`, history menu handlers | row type, line-boundary flags, colours |
| Connection workflow | open, cancel, close, send, completion/error handlers | connection state, IDs, queued open, port and threads |
| Cross-thread event transport and shutdown | payload structs, queue helpers, destructor, `OnFrameClose` | cancellation token, worker threads, shutdown flag |

The connection workflow is the highest-risk extraction because its fields form
one state machine. Moving individual connection methods into separate
translation units while leaving that state in `MainFrame` would only hide the
coupling. Move the state and behavior together instead.

The uncommitted history context-menu work in `MainFrame.cpp` and `MainFrame.h`
is part of the current baseline. Preserve it and move it into the new terminal
history component during extraction.

## 3. Proposed source structure

```text
DVN RS Terminal/
  App.cpp                       # unchanged application entry point
  MainFrame.h/.cpp              # top-level view and orchestration only
  CommandHistory.h/.cpp         # command-recall model, no wx window ownership
  TerminalHistoryView.h/.cpp    # rich terminal log and its context menu
  SerialSession.h/.cpp          # connection state machine and worker ownership
  SerialSessionEvents.h/.cpp    # typed UI-thread event declarations/payloads
  SerialPort.h/.cpp             # unchanged low-level Win32 transport
  SerialSettings.h              # unchanged protocol constants
  Status.h/.cpp                 # unchanged error text formatting
  ProductInfo.h                 # unchanged product metadata
```

`Events.h/.cpp` can be renamed to `SerialSessionEvents.h/.cpp` when the session
is extracted. Do that in the same commit that updates all includes and project
entries; do not temporarily maintain two competing event APIs.

### `CommandHistory`

This is a small stateful model with no dependency on controls:

```cpp
class CommandHistory {
public:
    explicit CommandHistory(std::size_t capacity = 100);
    void Add(const wxString& command);
    wxString Previous(const wxString& currentDraft);
    wxString Next();
    void ResetNavigation();
};
```

It owns the command list, navigation index, draft, and capacity. `MainFrame`
continues to handle the Up/Down key events, reads the current input value, and
places the returned value into the input control. This extraction makes recall
rules testable without constructing a frame.

If eliminating all wx dependencies from the model becomes valuable later, its
storage can change to `std::wstring`. That conversion is not needed for this
split and would add unrelated encoding churn.

### `TerminalHistoryView`

Implement this as a `wxTextCtrl` subclass. It owns:

- TX/RX/status/error colours and labels;
- current row type and line-start state;
- independent TX and RX CR/LF boundary tracking;
- byte and status rendering;
- automatic scrolling;
- copy-selected, copy-all, clear, and context-menu behavior; and
- the current Ctrl+A workaround.

Its public API should be narrow:

```cpp
class TerminalHistoryView final : public wxTextCtrl {
public:
    explicit TerminalHistoryView(wxWindow* parent);
    void AppendTransmit(std::span<const unsigned char> bytes);
    void AppendReceive(std::span<const unsigned char> bytes);
    void AppendStatus(const wxString& text);
    void AppendError(const wxString& text);
    void ResetStreamBoundaries();
};
```

The context-menu IDs should become private IDs of this class. Clearing the log
must reset all formatting and CR/LF state exactly as the current handler does.
`ResetStreamBoundaries` is called after a successful connection so data from a
previous session cannot affect CR/LF handling in a new session.

### `SerialSession`

This component owns the entire asynchronous connection state machine:

- `SerialPort`;
- disconnected/queued/opening/connected/closing state;
- connection IDs and stale-completion rejection;
- queued reconnect data;
- open cancellation token;
- open and send worker threads;
- `sendInProgress` state; and
- idempotent shutdown and joining.

Suggested command API:

```cpp
class SerialSession final {
public:
    enum class State { Disconnected, Queued, Opening, Connected, Closing };

    explicit SerialSession(wxEvtHandler& eventTarget);
    ~SerialSession();

    void Open(std::wstring portName);
    void CancelOrClose();
    void Send(std::vector<unsigned char> bytes);
    void Shutdown();

    State GetState() const;
    bool IsSendInProgress() const;
    const std::wstring& ConnectedPort() const;
};
```

Its notifications should carry owned payloads and be delivered to the UI
thread as typed wx events. Prefer outcome-oriented events over exposing worker
details:

- state changed, including the connected port when applicable;
- bytes received;
- bytes sent successfully (needed for the TX log);
- operation failed, with operation kind and `SerialFailure`.

Keep generation/connection IDs internal. Filtering stale callbacks is a
session invariant, not a view concern. `MainFrame` should never manipulate a
thread, cancellation token, `SerialPort`, or connection ID after this step.

`Shutdown()` must be safe to call more than once. Call it from the frame close
path; the session destructor calls it again as a safety net. It must mark the
session as shutting down before cancellation, join every worker, close the
port, and prevent any later event from being queued. The session must outlive
all events it has already posted to the frame.

### `MainFrame` after the split

Expected remaining responsibilities:

- build the connection row, terminal history view, and command row;
- enumerate and display ports (this may remain here because it directly
  preserves combo-box selection);
- validate/encode command input as ASCII plus the configured terminator;
- bind controls and session events;
- map the session snapshot to enabled controls, labels, focus, messages, and
  the terminal history view; and
- initiate orderly session shutdown when the frame closes.

The simple `OnSend`/`OnInputEnter` forwarding handlers can remain inline in
`MainFrame.cpp`; moving every two-line handler into a class would not improve
cohesion. A reasonable endpoint is roughly 200-300 lines for `MainFrame.cpp`
and a header containing widget/component ownership rather than transport
internals.

## 4. Dependency direction

Keep dependencies one-way:

```text
App
  -> MainFrame
       -> CommandHistory
       -> TerminalHistoryView
       -> SerialSession
            -> SerialPort
            -> SerialSessionEvents
       -> SerialSettings / Status
```

`SerialPort` must not know about wxWidgets or the frame. `SerialSession` may use
wx event types only at its event-delivery boundary. Neither extracted view/model
component should know about `MainFrame`.

## 5. Incremental implementation sequence

Each phase should compile and run before starting the next one. This keeps the
refactor reviewable and makes regressions easy to localize.

### Phase 0: establish the behavior baseline

1. Finish or temporarily checkpoint the current history context-menu work; do
   not refactor on top of a partially understood diff.
2. Build the current project in the configurations used by development
   (at minimum Debug x64; ideally all four Visual Studio configurations).
3. Record a short smoke-test checklist: port refresh/selection, open, cancel
   while opening, close, reconnect, ASCII rejection, send by button/Enter,
   Up/Down recall, TX/RX CR/LF rendering, copy/clear, I/O error, and window
   close during open/send.

### Phase 1: extract `CommandHistory`

1. Add `CommandHistory.h/.cpp` and move the capacity, list, index, and draft.
2. Replace `AddCommandToHistory` and `NavigateCommandHistory` with calls to the
   component from `SendInput` and `OnInputKeyDown`.
3. Add focused tests if a test target is introduced; otherwise exercise empty,
   capacity, draft restoration, and both navigation boundaries manually.
4. Update `.vcxproj` and `.vcxproj.filters` in the same change.

This is the smallest, lowest-risk extraction and establishes the desired
component ownership style.

### Phase 2: extract `TerminalHistoryView`

1. Create the subclass and move all formatting constants, rendering state,
   rendering helpers, menu IDs, and history-specific event handlers into it.
2. Replace the raw `wxTextCtrl* history_` with
   `TerminalHistoryView* history_` in `MainFrame`.
3. Replace generic `AppendBytes(type, ...)` calls with explicit transmit and
   receive methods, and `AppendStatus(text, bool)` with status/error methods.
4. Preserve the current clear confirmation and Ctrl+A workaround.
5. Verify split CR/LF across receive chunks and confirm a reconnect resets
   both stream-boundary flags.

After this phase, history behavior should be completely absent from
`MainFrame.h` apart from the view pointer.

### Phase 3: extract event contracts

1. Define public payload types and typed events in
   `SerialSessionEvents.h/.cpp`.
2. Make payloads own their strings/byte vectors; never pass pointers or
   references from worker threads.
3. Replace the anonymous payload structs in `MainFrame.cpp` without changing
   connection behavior yet.

This short transitional phase makes the boundary explicit before moving the
state machine. It may be combined with Phase 4 if keeping the intermediate
revision buildable would otherwise require duplicate event declarations.

### Phase 4: extract `SerialSession`

1. Move session fields and open/send/close/shutdown mechanics together.
2. Move callback queueing and stale-ID checks into the session.
3. Expose only commands, read-only state, and outcome events.
4. Convert frame event handlers into presentation logic: update the terminal
   view, status label, controls, dialogs, and focus.
5. Remove `SerialPort.h`, `<atomic>`, `<thread>`, connection IDs, cancellation
   fields, and worker containers from `MainFrame.h`.
6. Exercise cancellation and shutdown paths especially carefully; these are
   the highest-risk behavioral paths.

### Phase 5: simplify and normalize `MainFrame`

1. Consolidate duplicated UI refresh logic around one `UpdateControls` method
   that reads session state.
2. Centralize ASCII conversion into one small pure helper if `SendInput`
   remains difficult to read. Keep it local unless another caller needs it.
3. Remove obsolete declarations/includes and keep simple forwarding handlers
   close to their bindings.
4. Update the source tree section in `IMPLEMENTATION_PLAN.md` only after the
   new structure is implemented, so that document describes reality.

Do not extract layout construction into another class unless `MainFrame.cpp`
still remains hard to scan after these phases. A 50-70 line layout method is a
cohesive responsibility and is not, by itself, a reason for another layer.

## 6. Verification and acceptance criteria

### Build verification

- Debug Win32
- Release Win32
- Debug x64
- Release x64
- no new compiler warnings at the project's current warning level
- every new `.h/.cpp` appears in both `.vcxproj` and `.vcxproj.filters`

### Behavioral verification

- port selection survives refresh when the port remains available;
- opening, cancelling an open, closing, and reconnecting preserve current UI
  state and messages;
- a queued open starts only after cancelled-open cleanup completes;
- stale data/open/write/error events cannot affect a newer connection;
- send remains single-flight and never blocks the UI thread;
- non-ASCII input is rejected without clearing the input;
- successful TX and incoming RX bytes render with the same prefixes, colours,
  line breaks, and scrolling as before;
- CRLF split across read chunks is displayed as one line ending;
- command recall, draft restoration, and 100-command capacity are unchanged;
- history copy, clear confirmation, and Ctrl+A workaround are unchanged;
- closing the window during open, active receive, or send joins workers and
  produces no late access to the destroyed frame.

### Structural acceptance criteria

- `MainFrame.h` does not include `SerialPort.h` and declares no threads,
  atomics, cancellation tokens, connection IDs, or terminal formatting state;
- session generation IDs and stale-event filtering are private to
  `SerialSession`;
- terminal formatting and history-menu logic exist only in
  `TerminalHistoryView`;
- command recall state exists only in `CommandHistory`;
- `SerialPort` remains independent of wxWidgets;
- `MainFrame.cpp` reads as UI construction plus event-to-component
  coordination, with no low-level thread lifecycle code.

## 7. Risks and guardrails

- **Posted-event lifetime:** shutdown must stop producers and join workers
  before the frame or session is destroyed. Do not capture a naked frame
  pointer in work that can outlive shutdown.
- **State-machine drift:** move the connection fields and transitions as one
  unit. Avoid a temporary design where both frame and session can change the
  connection state.
- **Stale completion regression:** retain monotonically increasing IDs inside
  the session even if they disappear from frame code.
- **Behavior changes hidden in refactoring:** do not redesign serial settings,
  byte rendering, dialogs, or reconnect semantics in the extraction commits.
- **Over-fragmentation:** prefer the three cohesive components above. Add more
  files only when a new responsibility has an independently useful interface.

## 8. Suggested commit boundaries

1. `refactor: extract command history model`
2. `refactor: extract terminal history view`
3. `refactor: introduce serial session events`
4. `refactor: move connection lifecycle into serial session`
5. `refactor: simplify main frame orchestration`

Each commit should build independently and preserve the smoke-test behavior.
