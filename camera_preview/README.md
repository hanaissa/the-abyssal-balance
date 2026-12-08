# Camera preview tools

This folder is independent of `tests/`. The actual sensor configuration,
capture, frame validation and resource ownership are in
[`drivers/camera`](../drivers/camera/README.md).

`main.c` builds as `Camera_Preview` from the root with
`ABYSSAL_BUILD_CAMERA_PREVIEW=ON`, or as a standalone Pico SDK project using
this folder's CMakeLists.txt. It calls the public driver API, checks boundary
cases and two consecutive captures, then sends one CRC-protected frame over
USB. Commands `c` (scene) and `t` (bars) end after capture. The laptop requests
a scene with an LCD reply using `C <id>\n` when the prompt advertises OCR1.
The ID is 16 uppercase hex digits. Camera initialization owns I2C1 at 100 kHz;
only this preview build skips the LCD driver's duplicate bus setup. LCD setup
and camera capture run sequentially. Verify shared-bus pull-up voltage,
level shifting and the LCD address on the actual hardware before use.

From a Pico SDK shell at the repository root, enable and build the preview:

```powershell
cmake -S . -B build-main-pico -DABYSSAL_USE_PICO_SDK=ON -DABYSSAL_BUILD_CAMERA_PREVIEW=ON
cmake --build build-main-pico --target Camera_Preview
```

Keep the external pump supply off. Hold BOOTSEL while connecting the Pico,
release it when the RPI-RP2 drive appears, then copy
`build-main-pico/Camera_Preview.uf2` to that drive. The Pico reboots.
Use its USB serial port (COM3 below is an example).

Run the [laptop receiver](../laptop/ocr/README.md) to view and recognize the frame.

After the binary frame trailer, the Pico waits up to 30 seconds total for:

```text
OCR1|<id>|<frame_crc>|<status>|<length>|<text>|<reply_crc>\n
```

Both CRCs are eight uppercase hex digits. The frame CRC covers the raw RGB565
bytes. The reply CRC covers the ASCII prefix including the last pipe. OK carries
01?32 characters (ASCII letters, digits and spaces). FAIL and OVERFLOW carry
00 and an empty field. The firmware checks the entire line, then writes the
two text rows or a short error and an empty second row. The LCD driver pads
each row with spaces. The firmware accepts one result per boot; no retry or
display acknowledgment is sent. Pump drivers are not linked into the preview.
