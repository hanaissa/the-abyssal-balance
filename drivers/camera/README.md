# Camera transport

The camera and OCR run on the laptop (USB webcam and `laptop/ocr/ocr.py`).
The Pico has no camera. `CameraTransport.c` is the Pico side of the USB text
protocol: after a correct submission it asks the laptop for a reading, turns
the UV LEDs on once the laptop has answered the handshake, and receives the
recognized text. The reply packet is checked by
[`camera_preview/response.c`](../../camera_preview/response.c).
