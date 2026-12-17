# OCR reply parser

`response.c` reads and checks the `OCR1` reply packet the laptop sends back
over USB (request ID, CRC-32 from `crc32.h`, text length and characters).
It is linked into the game firmware and used by
[`drivers/camera/CameraTransport.c`](../drivers/camera/CameraTransport.c).
