# Laptop handwriting reader

The Pico takes a photo. This Python program reads it on the laptop and returns
the text through the same USB cable. Uppercase, lowercase and digits are kept.

## Run

From the project folder, with the updated station firmware on the Pico:

```powershell
build/venv-ocr/Scripts/python.exe tools/ocr/laptop.py --port COM3
```

Replace `COM3` with your Pico's actual port. Close other serial monitors and
leave this program running. It loads the model before opening USB. No cloud
account or extra cable is needed.

The latest photo, cropped OCR input, raw bytes and text are saved to
`output/ocr/camera-latest.png`, `camera-latest-text-line.png`,
`camera-latest.rgb565` and `camera-latest.txt`. Copy captures you want to keep;
the next capture overwrites these files. The LCD displays only a short portion
of long text; the laptop saves the complete result.

To read an existing photo:

```powershell
build/venv-ocr/Scripts/python.exe tools/ocr/laptop.py --image output/ocr/camera-ocr-v2-fresh-1.png
```

Use one clear line of writing. If automatic line selection picks the wrong
part, add `--crop X Y WIDTH HEIGHT` in pixels. The original photo stays intact.
The model cannot guarantee every person's handwriting, punctuation or unclear
cursive. Inspect the saved photo and input crop. No known message or expected
word is substituted for recognition.

## Firmware and setup

Pico builds default to `ABYSSAL_OCR_ON_LAPTOP=ON`. Build using:

```powershell
cmake -S . -B build/rfid-pico -DABYSSAL_OCR_ON_LAPTOP=ON -DABYSSAL_BUILD_CAMERA_PREVIEW=ON
cmake --build build/rfid-pico --target abyssal_balance CameraOCR_Test Camera_Preview
```

The station and CameraOCR_Test display laptop replies on the LCD.
Camera_Preview is photo-only: the Python program can also request its photo
and recognize it, but that preview does not initialize the LCD. No firmware
was flashed by this code change.

`ocr_read_text()` starts/polls a USB job. While `ocr_is_busy()` is true,
retain the captured frame and call again. The main loop keeps checking buttons.
Call `ocr_cancel()` before releasing a pending frame. IDs reject old replies;
the overall deadline is 120 seconds. USB writes can block up to the SDK's
default per-write timeout (500 ms); this is not hard-real-time transport.
If reset interrupts a binary transfer, restart Python and reconnect the Pico.
Truncated/corrupt pictures are rejected rather than recognized.

The old experimental Pico recognizer remains available with
`-DABYSSAL_OCR_ON_LAPTOP=OFF`; existing host model tests use that mode.

The Python environment lives in ignored `build/venv-ocr`. To recreate it with
Python 3.12, create a venv there, install CPU PyTorch from
`https://download.pytorch.org/whl/cpu`, then install `requirements-laptop.txt`.
The first run downloads the model into `build/ocr-model-cache`. Subsequent runs
reuse it; `--offline` prohibits downloads after the model is fully cached.
All photos are processed locally.

Model: https://huggingface.co/microsoft/trocr-base-handwritten
Revision: `eaacaf452b06415df8f10bb6fad3a4c11e609406`.
Both models were tested and misread all three saved development photos.
The results are in `output/ocr/laptop-evaluation.json` and
`output/ocr/base-evaluation.json` (0/3 exact for each). These are not held-out
accuracy estimates. The user separately approved testing this larger model.
This implementation is ready for further capture testing, not a verified fix
for arbitrary handwriting. A new, focused camera image is needed to separate
optical problems from model limitations. No hardware was connected during
these checks and no fresh capture has yet been taken.
TrOCR is designed for one text line per image. No new model training is needed.

These Python dependencies and USB APIs are explicitly approved exceptions;
see `docs/curriculum-exceptions.md`. Tutorial 8 covers serial concepts, not
this handwriting recognizer or USB image protocol.

Tests: `tests/OCR_Test/test_laptop.py` tests framing/cropping with a clearly
identified fake recognizer. `test_laptop_bridge.c` tests polling, stale IDs,
cancellation, deadlines and output bounds with USB mocks. These do not measure
handwriting accuracy or physical USB timing. Real hardware testing is pending.
