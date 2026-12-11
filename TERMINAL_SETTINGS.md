# Terminal settings for ExD1100-1700

Use the following serial-port settings to communicate with the device:

| Setting | Value |
| --- | --- |
| Baud rate | 9600 baud |
| Data bits | 8 |
| Parity | None |
| Stop bits | 1 |
| Flow control | None |
| Character encoding | ASCII |
| Transmit line ending | Carriage return (`CR`, `0x0D`) |
| Receive message ending | Carriage return (`CR`, `0x0D`) |

This configuration is commonly written as **9600 8-N-1**.

## Terminal behavior

- Select the COM port belonging to the serial adapter connected to the device.
- Configure the Enter key to send `CR`. Sending `CRLF` also works because the
  device ignores an `LF` received before a command.
- Do not enable hardware or software flow control.
- The device does not echo transmitted commands, so enable local echo in the
  terminal if you want to see what you type.
- Send one command at a time and wait for its complete response before sending
  the next command.
- Multi-line responses use line feed (`LF`, `0x0A`) between lines and end with
  `CR`.
- Commands and arguments are case-sensitive.

## Connection test

The device starts in human-readable user mode. After opening the port, send:

```text
ping<CR>
```

The expected response is:

```text
pong<CR>
```

To confirm the device identity, send:

```text
id<CR>
```

The expected response is:

```text
1117-1D3<CR>
```

If the terminal shows no response, first verify the selected COM port, the
adapter wiring, and that Enter sends `CR` rather than only `LF`.
