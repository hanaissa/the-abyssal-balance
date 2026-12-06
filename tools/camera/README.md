# Camera preview tools

This folder is independent of `tests/`. The actual sensor configuration,
capture, frame validation and resource ownership are in
[`drivers/camera`](../../drivers/camera/README.md).

`main.c` builds as `Camera_Preview` from the root with
`ABYSSAL_BUILD_CAMERA_PREVIEW=ON`, or as a standalone Pico SDK project using
this folder's CMakeLists.txt. It calls the public driver API, checks boundary
cases and two consecutive captures, then sends one CRC-protected frame over
USB. No other hardware driver is initialized.

After flashing the preview, run from the repository root:

```powershell
& .\.venv-camera\Scripts\python.exe tools/camera/receive.py --port COM3 --output build/camera.png
```

Use `--no-display` to save without opening a window or `--color-bars` for the
internal DSP pattern. Raw `.rgb565` sidecars preserve the received payload.
Python dependencies are in `requirements.txt`. Reconnect Pico USB normally
before another run; this preview performs one sequence per boot.

The preview now captures and transmits photos only. To read handwriting on
the laptop, use the single Python program in [the laptop OCR guide](../ocr/README.md).
The same USB cable is sufficient. The receiver's legacy `--ocr-roi` option
does not affect photo-only preview; use the laptop reader's `--crop` instead.
