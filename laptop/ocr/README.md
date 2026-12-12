# Laptop USB webcam OCR

Production uses a USB webcam connected directly to the laptop. The Pico sends
capture requests and receives OCR text over USB serial; it does not capture or
transmit images. OV7670 capture and preview are no longer supported build paths.

Install Tesseract with English language data and the Python dependencies:

```powershell
python -m pip install -r laptop/ocr/requirements.txt
```

Start the service before pressing Submit (close other COM3 monitors first):

```powershell
python laptop/ocr/ocr.py --game --port COM3 --webcam-index 1 --no-display
```

Use the correct webcam index for the laptop. A correct calibrated submission
starts the existing SYNC1/ARM1/C handshake. After UV settling, the Pico sends
`WEBCAM1 <request ID>`. The laptop opens the webcam, discards its initial frames,
saves a fresh PNG in `captures/`, and performs OCR automatically. No keyboard
capture is needed. Each attempt opens and releases the webcam. Existing files
are never overwritten. Use `--output bench/scene.png` for a name under captures;
collisions get numeric suffixes. Omit `--no-display` to show the captured image.

The reply preserves the existing OCR1 request ID, packet CRC, status, and text
validation. Its image CRC field is zero because no image passes through the
Pico. The Pico accepts only the pending request, displays accepted text, and
retains existing Reset, failure/retry, UV timeout, and pump behavior. A missing
webcam or failed OCR produces a failure reply, never fabricated text.

The OCR algorithm is unchanged: grayscale, Tesseract English sparse-text mode
(PSM 11), confidence threshold 50, and up to 32 ASCII letters/digits/spaces.
Gameplay uses an 8-second engine timeout within the existing firmware budget;
offline OCR retains its 20-second timeout.

For one webcam capture without the Pico, omit --game. Offline tools remain:

```powershell
python laptop/ocr/ocr.py --webcam-index 1 --no-display
python laptop/ocr/ocr.py --image captures/example.png
python laptop/ocr/ocr.py --generate "Dune 47"
```

Production water input is GP28/ADC2 with bands 25..37, 1856..1988,
2025..2112, and 2304..2340. Submission tolerance is +/-30 calibrated units.
