"""Production laptop webcam capture, saving, and Pico text-protocol checks."""
import io
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from laptop.ocr import ocr
import cv2
import numpy as np


class WebcamTests(unittest.TestCase):
    def args(self, **changes):
        values = dict(webcam_index=1, output=None, no_display=True, port='TEST')
        values.update(changes)
        return SimpleNamespace(**values)

    def test_fresh_frame_saved_and_recognized_without_changing_pixels(self):
        frames = [np.full((12, 18, 3), i * 20, np.uint8) for i in range(6)]
        camera = Mock()
        camera.isOpened.return_value = True
        camera.read.side_effect = [(True, frame) for frame in frames]
        with tempfile.TemporaryDirectory() as folder, patch.object(ocr, 'CAPTURES', Path(folder)), \
                patch.object(cv2, 'VideoCapture', return_value=camera), \
                patch.object(ocr, 'recognize_text', return_value=('ok', 'Ab 47')) as recognize:
            path, status, text = ocr.process_webcam(self.args(), cv2)
            np.testing.assert_array_equal(cv2.imread(str(path)), frames[-1])
            self.assertIs(recognize.call_args.args[0], frames[-1])
            self.assertEqual(recognize.call_args.kwargs, {'timeout': 8})
            self.assertEqual((status, text), ('ok', 'Ab 47'))
        camera.release.assert_called_once()
        self.assertEqual(camera.read.call_count, 6)

    def test_existing_capture_is_not_overwritten(self):
        frame = np.zeros((12, 18, 3), np.uint8)
        camera = Mock()
        camera.read.return_value = (True, frame)
        with tempfile.TemporaryDirectory() as folder, patch.object(ocr, 'CAPTURES', Path(folder)), \
                patch.object(cv2, 'VideoCapture', return_value=camera), \
                patch.object(ocr, 'recognize_text', return_value=('ok', 'X')):
            original = Path(folder) / 'scene.png'
            original.write_bytes(b'original')
            path, _, _ = ocr.process_webcam(self.args(output=Path('scene.png')), cv2)
            self.assertEqual(path.name, 'scene-1.png')
            self.assertEqual(original.read_bytes(), b'original')

    def test_unavailable_or_failed_camera_is_released(self):
        for opened in (False, True):
            camera = Mock()
            camera.isOpened.return_value = opened
            camera.read.return_value = (False, None)
            with patch.object(cv2, 'VideoCapture', return_value=camera):
                with self.assertRaises(OSError):
                    ocr.process_webcam(self.args(), cv2)
            camera.release.assert_called_once()

    def test_game_handshake_automatically_captures_and_sends_validated_text(self):
        self.game_session(None, 'OK', 'Ab 47')

    def test_capture_failure_sends_failure_instead_of_inventing_text(self):
        self.game_session(OSError('camera unavailable'), 'FAIL', '')

    def game_session(self, error, expected_status, expected_text):
        sync, request = '0123456789ABCDEF', 'FEDCBA9876543210'

        class Port:
            def __init__(self):
                self.input = io.BytesIO(b'REWARD1\n')
                self.writes = []
                self.closed = False
                self.replied = False

            def read(self, count):
                if self.replied:
                    raise KeyboardInterrupt()
                return self.input.read(count)

            def reset_input_buffer(self):
                self.input = io.BytesIO()

            def write(self, data):
                self.writes.append(data)
                if b'SYNC1 ' in data:
                    self.input = io.BytesIO(f'SYNC_ACK1 {sync}\n'.encode())
                elif data.startswith(b'ARM1 '):
                    self.input = io.BytesIO(f'READY1 {sync} {request}\n'.encode())
                elif data.startswith(b'C '):
                    self.input = io.BytesIO(f'WEBCAM1 {request}\n'.encode())
                elif data.startswith(b'OCR1|'):
                    self.replied = True
                return len(data)

            def close(self):
                self.closed = True

        port = Port()
        serial = SimpleNamespace(Serial=Mock(return_value=port))
        with patch.object(ocr.secrets, 'token_hex', side_effect=[sync, request]), \
                patch.object(ocr, 'process_webcam', side_effect=error,
                             return_value=(Path('capture.png'), 'ok', 'Ab 47')) as capture:
            with self.assertRaises(KeyboardInterrupt):
                ocr.repeat_sessions(self.args(), serial, cv2)
        capture.assert_called_once()
        self.assertTrue(port.closed)
        packet = port.writes[-1]
        prefix, crc = packet.rstrip(b'\n').rsplit(b'|', 1)
        self.assertEqual(int(crc, 16), zlib.crc32(prefix + b'|'))
        self.assertEqual(packet, ocr.response_packet(request, 0, expected_status.lower(), expected_text))
        self.assertEqual(len(port.writes), 4)  # SYNC, ARM, capture authorization, OCR text.


if __name__ == '__main__':
    unittest.main()
