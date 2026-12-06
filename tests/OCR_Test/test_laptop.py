"""Protocol/crop tests. These do not claim handwriting recognition accuracy."""
import io
import shutil
import subprocess
from pathlib import Path
import sys
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "ocr"))
from laptop import prepare_image, reply_packet, serve


class FakePort(io.BytesIO):
    def __init__(self, data):
        super().__init__(data)
        self.replies = []

    def write(self, data):
        self.replies.append(data)
        return len(data)

    def readline(self, size=-1):
        line = super().readline(size)
        if not line:
            raise KeyboardInterrupt
        return line


class FakeReader:
    def read(self, image):
        return "Hello 123"


class LaptopTests(unittest.TestCase):
    def test_c_usb_bridge(self):
        compiler = shutil.which("gcc") or "C:/MinGW/bin/gcc.exe"
        if not Path(compiler).exists():
            self.skipTest("Host C compiler is not available")
        with tempfile.TemporaryDirectory() as temp:
            folder = Path(temp)
            sdk = folder / "pico"
            sdk.mkdir()
            (sdk / "stdlib.h").write_text(
                '#include <stdint.h>\n#include <stdbool.h>\n'
                'uint32_t time_us_32(void);\nint getchar_timeout_us(uint32_t timeout);\n'
                'int stdio_put_string(const char *, int, bool, bool);\n')
            (sdk / "stdio_usb.h").write_text('#include <stdbool.h>\nbool stdio_usb_connected(void);\n')
            executable = folder / "bridge.exe"
            subprocess.run([compiler, '-std=c11', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
                            '-DABYSSAL_USE_PICO_SDK=1', '-I' + str(folder),
                            '-I' + str(ROOT / 'drivers/camera'), '-I' + str(ROOT / 'include'),
                            str(ROOT / 'drivers/camera/LaptopOCR.c'),
                            str(ROOT / 'tests/OCR_Test/test_laptop_bridge.c'),
                            '-o', str(executable)], check=True, capture_output=True)
            result = subprocess.run([str(executable)], check=True, capture_output=True, text=True)
            self.assertIn('Laptop bridge failures: 0', result.stdout)

    def test_case_preserving_safe_reply(self):
        self.assertEqual(reply_packet(7, "Hello\n123"), b"OCR_RESULT 7 Hello 123\n")
        for text in ("", "x" * 256, "abc\x00", "abc\u00e9"):
            with self.subTest(text=text), self.assertRaises(ValueError):
                reply_packet(7, text)
        for request in (0, -1, 0x100000000):
            with self.assertRaises(ValueError):
                reply_packet(request, "Hello")

    def test_crop_validation_and_blank(self):
        # NOT IN CURRICULUM: Pillow image fixture; approved laptop OCR tests.
        from PIL import Image
        blank = Image.new("RGB", (320, 240), "white")
        for crop in (None, (-1, 0, 10, 10), (310, 0, 20, 10)):
            with self.subTest(crop=crop), self.assertRaises(ValueError):
                prepare_image(blank, crop)

    def test_large_characters_are_not_dropped(self):
        # NOT IN CURRICULUM: Pillow generated crop regression; approved image tests.
        from PIL import Image, ImageDraw, ImageOps
        image = Image.new("RGB", (500, 100), "white")
        ImageDraw.Draw(image).text((20, 15), "Hello 123", fill="black", font_size=48)
        bounds = ImageOps.invert(image.convert("L")).getbbox()
        line = prepare_image(image)
        self.assertGreaterEqual(line.width, bounds[2] - bounds[0])

    def test_full_usb_round_trip_saves_photo(self):
        # NOT IN CURRICULUM: Pillow image fixture; approved laptop protocol test.
        from PIL import Image, ImageDraw
        image = Image.new("RGB", (320, 240), "white")
        ImageDraw.Draw(image).text((30, 40), "Hello 123", fill="black", font_size=24)
        payload = bytearray()
        rgb = image.tobytes()
        for offset in range(0, len(rgb), 3):
            r, g, b = rgb[offset:offset + 3]
            pixel = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3
            payload.extend((pixel >> 8, pixel & 255))
        header = f"ABYSSAL_RGB565 1 320 240 153600 {zlib.crc32(payload):08X}\n".encode()
        port = FakePort(b"OCR_REQUEST 5 0 0 0 0 0 0 1\n" + header + payload + b"\nEND_RGB565\n")
        with tempfile.TemporaryDirectory() as temp:
            output = Path(temp) / "photo.png"
            with self.assertRaises(KeyboardInterrupt):
                serve(port, FakeReader(), output)
            self.assertEqual(port.replies, [b"OCR_RESULT 5 Hello 123\n"])
            self.assertTrue(output.exists())
            self.assertEqual(output.with_suffix(".rgb565").read_bytes(), payload)
            self.assertEqual(output.with_suffix(".txt").read_text().strip(), "Hello 123")

    def test_corrupt_frame_does_not_recognize(self):
        port = FakePort(b"OCR_REQUEST 5 0 0 0 0 0 0 1\n"
                        b"ABYSSAL_RGB565 1 320 240 153600 00000001\n" +
                        bytes(153600) + b"\nEND_RGB565\n")
        with tempfile.TemporaryDirectory() as temp:
            output = Path(temp) / "bad.png"
            with self.assertRaises(KeyboardInterrupt):
                serve(port, FakeReader(), output)
            self.assertEqual(port.replies, [b"OCR_ERROR 5\n"])
            self.assertFalse(output.exists())


if __name__ == "__main__":
    unittest.main()
