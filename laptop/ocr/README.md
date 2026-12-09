# Laptop OCR

Install the local engine with English language data and install the Python
wrapper in the camera environment. Run these commands from the repository root:

```powershell
winget install --id UB-Mannheim.TesseractOCR --exact --source winget
& .\.venv-camera\Scripts\python.exe -m pip install -r laptop/ocr/requirements.txt
& .\.venv-camera\Scripts\python.exe laptop/ocr/ocr.py --image captures/historical/camera-ocr-white-paper-4.png
& .\.venv-camera\Scripts\python.exe laptop/ocr/ocr.py --port COM3
```

For a fresh checkout create the environment first with `py -m venv .venv-camera`.
If you installed Tesseract outside its usual Program Files location, put
the directory containing `tesseract.exe` on PATH. The engine, English model
and wrapper run locally after installation. See the
[Tesseract installation guide](https://tesseract-ocr.github.io/tessdoc/Installation.html)
and [pytesseract package](https://pypi.org/project/pytesseract/).

Offline mode reads the named image without opening USB or writing a capture.
Live mode validates and saves the frame, opens its preview, and recognizes
the same pixels. Press a key in the window after reading the console result.
Use `--no-display` for live operation without the window.

For the game firmware, close the serial monitor and run the laptop service
before pressing Submit. Use the COM port assigned to your Pico.

```powershell
& .\.venv-camera\Scripts\python.exe laptop/ocr/ocr.py --game --port COM3 --no-display
```

A correct submission starts the existing camera handshake and returns the OCR
text to the Pico automatically. Reset on the Pico starts the next round.

`recognize_text` converts the complete frame to grayscale and calls Tesseract
in sparse-text mode (PSM 11). It joins recognized words with single spaces, keeps
their capitalization, and returns a status and the full text. Exit code 0
means the text fits 32 ASCII letters, digits and spaces. Code 2 means empty,
unsupported characters, low word confidence (below 50), or overflow; the console shows the full result.
Code 1 indicates a processing or installation error. An accepted result can
still contain recognition errors, especially for similar glyphs or background
markings. When the live scene prompt advertises OCR1, the laptop keeps USB open through
recognition and sends the status before waiting for the preview window to close.
Only accepted text is included in the reply. The full candidate stays in the
laptop diagnostics. Offline images, color bars and older firmware use no reply.

The receiver checks dimensions, length, CRC32 and trailer before saving.
Look in the repository-root `captures/` directory for a timestamped PNG
and the matching original `.rgb565` bytes. Both absolute paths are printed.
OpenCV displays the same pixels encoded in the PNG. Press any key to close.
Use `--no-display` for headless use or `--color-bars` for a sensor test pattern.

For a custom name use `--output bench/scene.png` (relative to `captures/`).
If either filename exists, both new files get the same numeric suffix.
Reconnect the Pico normally to repeat; the preview sends one frame per boot.

See the [preview firmware instructions](../../camera_preview/README.md) for building and flashing.

Generate a printed test image from the repository root:

```powershell
& .\.venv-camera\Scripts\python.exe laptop/ocr/ocr.py --generate "Dune 47"
```

The command prints the absolute PNG path under `captures/test-images/`.
Pass that path to `--image` for offline OCR. Live captures default to
timestamped PNG/RGB565 pairs directly under `captures/`. Output directories
are based on the application's location, even when launched from another folder.
