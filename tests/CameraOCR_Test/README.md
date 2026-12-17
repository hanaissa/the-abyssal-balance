# Camera and OCR tests

The camera and OCR run on the laptop; these are host tests run with Python:

```powershell
python tests/CameraOCR_Test/test_webcam.py     # laptop webcam capture, saving, protocol
python tests/CameraOCR_Test/test_response.py   # Pico OCR reply parser (camera_preview/response.c)
```

`test_response.py` compiles `response.c` with gcc, which must be on PATH.
