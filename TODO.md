# TODO

## Before publishing

- [ ] Add a Windows resource file with executable metadata:
  - product name and description;
  - version number;
  - publisher/company name;
  - original executable name;
  - copyright information.
- [ ] Create a complete README covering:
  - what the program does and which device it targets;
  - supported Windows versions and prerequisites;
  - serial settings and expected connection behavior;
  - how to build it, including the `WXWIN5` environment variable;
  - how to run it and perform the `ping`/`id` connection check;
  - basic operation: choose a port, open it, send commands, inspect history,
    close the connection;
  - troubleshooting for missing, busy, or disconnected COM ports.
- [ ] Add README screenshots at these points:
  - near the introduction: the complete application window while connected;
  - beside basic operation: port selection and the Open/Close controls;
  - beside sending commands: a `ping`/`pong` example in terminal history;
  - beside troubleshooting: an example connection or communication error.
- [ ] Create an installer using the same routine and packaging pattern as the
  existing program from which this project's tech stack was adopted.
- [ ] Ensure the installer includes or installs the required Microsoft Visual
  C++ runtime dependencies.
- [x] Clean up the completed serial-port open worker when its completion event
  is handled so its Windows thread handle is released before application
  shutdown.
- [ ] Perform the manual release and hardware checks documented in
  `IMPLEMENTATION_PLAN.md` and `TERMINAL_SETTINGS.md`.
