import io
import time
import unittest
from tempfile import TemporaryDirectory
from unittest.mock import patch
import zlib
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'laptop' / 'ocr'))
import ocr
from ocr import receive_frame, rgb565_to_bgr


class TransferTests(unittest.TestCase):
    def packet(self, payload=None, checksum=None, dimensions=b'160 120 38400', trailer=b'\nEND_RGB565\n'):
        payload = bytes(range(256)) * 150 if payload is None else payload
        checksum = zlib.crc32(payload) if checksum is None else checksum
        return io.BytesIO(b'boot\r\nABYSSAL_RGB565 1 ' + dimensions +
                          f' {checksum:08X}\r\n'.encode() + payload + trailer)

    def read(self, stream):
        return receive_frame(stream, time.monotonic()+1, log=lambda _: None)

    def test_binary_all_values(self):
        width, height, data = self.read(self.packet())
        self.assertEqual((width, height, len(data)), (160, 120, 38400))
        self.assertEqual(data[:256], bytes(range(256)))

    def test_qvga_full_frame(self):
        payload = bytes(range(256)) * 600
        width, height, data = self.read(self.packet(payload=payload, dimensions=b'320 240 153600'))
        self.assertEqual((width, height, len(data)), (320, 240, 153600))
        self.assertEqual(data, payload)

    def test_qvga_reject_bad_packets(self):
        payload = bytes(range(256)) * 600
        for packet in (
                self.packet(payload=payload, dimensions=b'320 240 38400'),
                self.packet(payload=payload[:-1], dimensions=b'320 240 153600', trailer=b''),
                self.packet(payload=payload, dimensions=b'320 240 153600', checksum=0),
                self.packet(payload=payload, dimensions=b'640 480 614400')):
            with self.subTest(packet=packet), self.assertRaises((ValueError, TimeoutError)):
                self.read(packet)

    def test_reject_bad_packets(self):
        for packet in (self.packet(checksum=0), self.packet(payload=b'cut'),
                       self.packet(dimensions=b'160 119 38400'), self.packet(trailer=b'bad')):
            with self.subTest(packet=packet), self.assertRaises((ValueError, TimeoutError)):
                self.read(packet)

    def test_device_error(self):
        with self.assertRaises(RuntimeError):
            self.read(io.BytesIO(b'ERROR initialization: no sensor\n'))

    def test_rgb_colors_and_order(self):
        expected = bytes((0,0,255, 0,255,0, 255,0,0, 255,255,255, 0,0,0))
        self.assertEqual(rgb565_to_bgr(bytes.fromhex('f80007e0001fffff0000')), expected)
        self.assertEqual(rgb565_to_bgr(bytes.fromhex('00f8e0071f00ffff0000'), 'little'), expected)
        with self.assertRaises(ValueError):
            rgb565_to_bgr(b'\0')


class SaveTests(unittest.TestCase):
    def test_timestamp_names(self):
        with TemporaryDirectory() as temp, patch.object(ocr, 'CAPTURES', Path(temp)):
            first, raw = ocr.save_capture(b'raw', b'png')
            second, _ = ocr.save_capture(b'new', b'new')
            self.assertRegex(first.name, r'^capture-\d{8}-\d{6}-\d{6}\.png$')
            self.assertNotEqual(first, second)
            self.assertEqual(raw, first.with_suffix('.rgb565'))

    def test_custom_collisions_preserve_both_files(self):
        with TemporaryDirectory() as temp, patch.object(ocr, 'CAPTURES', Path(temp)):
            root = Path(temp).resolve()
            (root / 'scene.png').write_bytes(b'old png')
            (root / 'scene-1.rgb565').write_bytes(b'old raw')
            png, raw = ocr.save_capture(b'new raw', b'new png', Path('scene.png'))
            self.assertEqual(png, root / 'scene-2.png')
            self.assertEqual(raw, root / 'scene-2.rgb565')
            self.assertEqual((png.read_bytes(), raw.read_bytes()), (b'new png', b'new raw'))
            self.assertEqual((root / 'scene.png').read_bytes(), b'old png')
            self.assertEqual((root / 'scene-1.rgb565').read_bytes(), b'old raw')
            self.assertFalse((root / 'scene-1.png').exists())

    def test_receiver_saves_only_valid_transfers(self):
        import cv2
        import numpy as np
        packets = TransferTests()
        with TemporaryDirectory() as temp, patch.object(ocr, 'CAPTURES', Path(temp)), \
                patch.object(sys, 'argv', ['ocr.py', '--no-display']):
            for packet in (packets.packet(checksum=0), packets.packet(payload=b'cut')):
                with patch('serial.Serial', return_value=packet), self.assertRaises(SystemExit):
                    ocr.main()
                self.assertEqual(list(Path(temp).iterdir()), [])
            with patch('serial.Serial', return_value=packets.packet()):
                ocr.main()
            png, = Path(temp).glob('*.png')
            data = png.with_suffix('.rgb565').read_bytes()
            self.assertEqual(data, bytes(range(256)) * 150)
            expected = np.frombuffer(rgb565_to_bgr(data), np.uint8).reshape(120, 160, 3)
            np.testing.assert_array_equal(cv2.imread(str(png)), expected)


if __name__ == '__main__':
    unittest.main()
