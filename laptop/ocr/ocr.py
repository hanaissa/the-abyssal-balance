"""USB webcam OCR on the laptop; Pico exchanges request IDs and text only."""
import argparse
from datetime import datetime
from pathlib import Path
import re
import secrets
import shutil
import time
import zlib

CAPTURES = Path(__file__).resolve().parents[2] / 'captures'


def generate_test_image(text):
    """Render a printed OCR sample and return its absolute PNG path."""
    import cv2
    import numpy as np

    if not re.fullmatch(r'[A-Za-z0-9 ]{1,128}', text) or not text.strip():
        raise ValueError('Use 1 to 128 letters, digits or spaces for the sample')
    font = cv2.FONT_HERSHEY_SIMPLEX
    (width, height), baseline = cv2.getTextSize(text, font, 1.5, 2)
    image = np.full((height + baseline + 40, width + 40), 255, dtype=np.uint8)
    cv2.putText(image, text, (20, 20 + height), font, 1.5, 0, 2, cv2.LINE_AA)
    ok, encoded = cv2.imencode('.png', image)
    if not ok:
        raise OSError('OpenCV failed to encode the test image')

    directory = CAPTURES / 'test-images'
    directory.mkdir(parents=True, exist_ok=True)
    stem = datetime.now().strftime('synthetic-%Y%m%d-%H%M%S-%f')
    suffix = 0
    while True:
        name = stem if suffix == 0 else f'{stem}-{suffix}'
        path = directory / f'{name}.png'
        try:
            stream = path.open('xb')
        except FileExistsError:
            suffix += 1
            continue
        try:
            with stream:
                stream.write(encoded)
        except OSError:
            path.unlink()
            raise
        return path


# UV ink glows cyan; under the UV LED the board looks lavender-blue. OpenCV
# hue runs 0..179: the ink measured 90..100, the board 107..114 (2026-12-13).
# Re-measured 2026-12-17: ink 100..108, board 113..116, so the top was raised.
INK_HUE = (85, 106)
INK_MIN_SATURATION = 40
INK_MIN_VALUE = 120
# Webcam exposure: None = the camera's automatic setting. If UV glare turns
# the letters white in the saved photo, try a manual value such as -5
# (more negative = darker).
WEBCAM_EXPOSURE = None


def ink_text_image(bgr):
    """Black-on-white image of only the cyan UV ink, cropped to the text.

    Returns None when no letter-sized cyan marks are found."""
    import cv2
    import numpy as np

    hsv = cv2.cvtColor(bgr, cv2.COLOR_BGR2HSV)
    hue, saturation, value = cv2.split(hsv)
    mask = ((hue >= INK_HUE[0]) & (hue <= INK_HUE[1]) &
            (saturation >= INK_MIN_SATURATION) & (value >= INK_MIN_VALUE)).astype(np.uint8) * 255
    mask = cv2.morphologyEx(mask, cv2.MORPH_OPEN, np.ones((3, 3), np.uint8))
    count, labels, stats, _ = cv2.connectedComponentsWithStats(mask)
    height = mask.shape[0]
    keep = np.zeros_like(mask)
    min_area = 150 * (height / 1080) ** 2
    for i in range(1, count):
        _, _, _, h, area = stats[i]
        # Letter strokes: not specks, not large glowing areas.
        if area >= min_area and height * 0.03 <= h <= height * 0.4:
            keep[labels == i] = 255
    ys, xs = np.nonzero(keep)
    if len(xs) == 0:
        return None
    x0, x1, y0, y1 = xs.min(), xs.max(), ys.min(), ys.max()
    pad = 30
    crop = keep[max(0, y0 - pad):y1 + pad + 1, max(0, x0 - pad):x1 + pad + 1]
    crop = cv2.dilate(crop, np.ones((3, 3), np.uint8))
    scale = 120.0 / max(1, y1 - y0)       # text about 120 pixels tall
    crop = cv2.resize(crop, None, fx=scale, fy=scale, interpolation=cv2.INTER_AREA)
    return 255 - crop


def _tesseract(image, psm, timeout):
    import pytesseract

    result = pytesseract.image_to_data(image, lang='eng', config=f'--psm {psm}',
                                       output_type=pytesseract.Output.DICT, timeout=timeout)
    return [(word, float(score)) for word, score in zip(result['text'], result['conf'])
            if word.strip()]


def _judge(words):
    """Status, text and mean confidence for one OCR attempt."""
    text = ' '.join(word for word, score in words)
    mean = sum(score for word, score in words) / len(words) if words else 0.0
    if not text:
        return 'empty', '', mean
    if len(text) > 32:
        return 'overflow', text, mean
    if not re.fullmatch(r'[A-Za-z0-9 ]+', text):
        return 'unsupported characters', text, mean
    if any(score < 50 for word, score in words):
        return 'low confidence', text, mean
    return 'ok', text, mean


def _use_installed_tesseract():
    # WinGet's default installation can be used before PATH is refreshed.
    installed = Path(r'C:\Program Files\Tesseract-OCR\tesseract.exe')
    if not shutil.which('tesseract') and installed.is_file():
        import pytesseract
        pytesseract.pytesseract.tesseract_cmd = str(installed)


def recognize_text(bgr, timeout=20):
    """Return the display status and complete one-line text from image pixels.

    UV ink is read first; printed dark text (--generate samples) falls back
    to the original grayscale method."""
    import cv2

    _use_installed_tesseract()
    ink = ink_text_image(bgr)
    if ink is not None:
        status, text, _ = _judge(_tesseract(ink, 7, timeout))   # one line of text
        return status, text
    gray = cv2.cvtColor(bgr, cv2.COLOR_BGR2GRAY)
    status, text, _ = _judge(_tesseract(gray, 11, timeout))
    return status, text


def response_packet(request_id, frame_crc, status, text):
    """Only an accepted ASCII candidate goes on the wire."""
    if len(text) > 32 or status == 'overflow':
        code, body = 'OVERFLOW', ''
    elif status == 'ok' and re.fullmatch(r'[A-Za-z0-9 ]{1,32}', text):
        code, body = 'OK', text
    else:
        code, body = 'FAIL', ''
    prefix = f'OCR1|{request_id}|{frame_crc:08X}|{code}|{len(body):02}|{body}|'.encode('ascii')
    return prefix + f'{zlib.crc32(prefix):08X}\n'.encode('ascii')


def write_message(port, message):
    if port.write(message) != len(message):
        raise OSError('Partial USB write')


def wait_control(port, expected, deadline):
    """Discard residual bytes with fixed storage; accept only the fresh exact ACK."""
    line = bytearray()
    discard = False
    while time.monotonic() < deadline:
        block = port.read(1)
        if not block:
            continue
        byte = block[0]
        if byte == 10:
            if not discard and bytes(line).removesuffix(b'\r') == expected:
                return
            line.clear()
            discard = False
        elif not discard:
            if len(line) >= 88 or (byte != 13 and not 32 <= byte <= 126):
                line.clear()
                discard = True
            else:
                line.append(byte)
    raise TimeoutError('Synchronization deadline expired')


def synchronize(port, sync_id, request_id, deadline):
    for identifier in (sync_id, request_id):
        if not re.fullmatch(r'[0-9A-F]{16}', identifier):
            raise ValueError('Invalid synchronization/request ID')
    if sync_id == request_id:
        raise ValueError('Synchronization and request IDs must differ')
    # NOT IN CURRICULUM: owner explicitly approved reset_input_buffer only as
    # preparation for this acknowledged Stage 4A handshake. It is not the barrier.
    port.reset_input_buffer()
    write_message(port, f'\nSYNC1 {sync_id}\n'.encode('ascii'))
    wait_control(port, f'SYNC_ACK1 {sync_id}'.encode('ascii'), deadline)
    write_message(port, f'ARM1 {sync_id} {request_id}\n'.encode('ascii'))
    wait_control(port, f'READY1 {sync_id} {request_id}'.encode('ascii'), deadline)
    # No buffer clearing after either acknowledgment.
    write_message(port, f'C {request_id}\n'.encode('ascii'))


def process_webcam(args, cv2):
    """Capture fresh laptop-owned pixels; no Pico camera or RGB565 transfer."""
    import os
    backend = cv2.CAP_DSHOW if os.name == 'nt' else cv2.CAP_ANY
    camera = cv2.VideoCapture(args.webcam_index, backend)
    try:
        if not camera.isOpened():
            raise OSError(f'USB webcam {args.webcam_index} unavailable; check --webcam-index')
        camera.set(cv2.CAP_PROP_FRAME_WIDTH, 1920)
        camera.set(cv2.CAP_PROP_FRAME_HEIGHT, 1080)
        if WEBCAM_EXPOSURE is None:
            camera.set(cv2.CAP_PROP_AUTO_EXPOSURE, 0.75)   # DirectShow: automatic
        else:
            camera.set(cv2.CAP_PROP_AUTO_EXPOSURE, 0.25)   # DirectShow: manual
            camera.set(cv2.CAP_PROP_EXPOSURE, WEBCAM_EXPOSURE)
        # Open only for this request, discard initial frames, then OCR fresh pixels.
        frame = None
        for _ in range(10):
            ok, frame = camera.read()
            if not ok or frame is None:
                raise OSError('USB webcam failed to capture a frame')
    finally:
        camera.release()
    ok, encoded = cv2.imencode('.png', frame)
    if not ok:
        raise OSError('OpenCV failed to encode webcam image')
    root = CAPTURES.resolve()
    name = args.output or Path(datetime.now().strftime('webcam-%Y%m%d-%H%M%S-%f.png'))
    target = (root / name).resolve()
    if root not in target.parents or target.suffix.lower() != '.png':
        raise ValueError('Output must be a .png path inside captures/')
    target.parent.mkdir(parents=True, exist_ok=True)
    suffix = 0
    while True:
        path = target if suffix == 0 else target.with_name(f'{target.stem}-{suffix}.png')
        try:
            with path.open('xb') as image:
                image.write(encoded.tobytes())
            break
        except FileExistsError:
            suffix += 1
    if not args.no_display:
        cv2.namedWindow('Abyssal Balance - USB webcam', cv2.WINDOW_NORMAL)
        cv2.imshow('Abyssal Balance - USB webcam', frame)
        cv2.waitKey(1)
    # Fit the existing Pico OCR/UV deadlines; other OCR modes retain 20 seconds.
    status, text = recognize_text(frame, timeout=8)
    return path, status, text


def repeat_sessions(args, serial, cv2):
    """Automatically capture the USB webcam after each correct game submission."""
    port = None
    previous = ('', '')
    try:
        while True:
            try:
                if port is None:
                    port = serial.Serial(args.port, 115200, timeout=0.2, write_timeout=3)
                    port.dtr = True
                    print('Waiting for a correct submission on the Pico.', flush=True)
                try:
                    wait_control(port, b'REWARD1', time.monotonic() + 60)
                except TimeoutError:
                    continue
                sync_id = secrets.token_hex(8).upper()
                request_id = secrets.token_hex(8).upper()
                if sync_id in previous or request_id in previous or sync_id == request_id:
                    continue
                previous = (sync_id, request_id)
                synchronize(port, sync_id, request_id, time.monotonic() + 3)
                wait_control(port, f'WEBCAM1 {request_id}'.encode('ascii'), time.monotonic() + 3)
                status, text = 'failed', ''
                try:
                    path, status, text = process_webcam(args, cv2)
                    print(f'Image: {path}', flush=True)
                finally:
                    # No Pico image exists: frame CRC is zero. Packet CRC and fresh
                    # request ID still validate the reply against this submission.
                    write_message(port, response_packet(request_id, 0, status, text))
                print(f'OCR {status} ({len(text)} characters): {ascii(text)}', flush=True)
            except (OSError, ValueError, RuntimeError, cv2.error) as error:
                print(f'Webcam session failed: {error}', flush=True)
                if port is not None:
                    port.close()
                    port = None
    finally:
        if port is not None:
            port.close()
        if not args.no_display:
            cv2.destroyAllWindows()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group()
    source.add_argument('--game', action='store_true', help='Serve automatic Pico gameplay webcam requests')
    source.add_argument('--image', type=Path, help='Recognize an existing image offline')
    source.add_argument('--generate', metavar='TEXT', help='Generate a printed OCR sample')
    parser.add_argument('--port', default='COM3')
    parser.add_argument('--webcam-index', type=int, default=1)
    parser.add_argument('--output', type=Path, help='PNG path relative to captures/')
    parser.add_argument('--no-display', action='store_true')
    args = parser.parse_args()
    try:
        import cv2
        if args.generate is not None:
            print(f'Saved synthetic image: {generate_test_image(args.generate)}')
            return 0
        if args.image:
            path = args.image.resolve()
            frame = cv2.imread(str(path))
            if frame is None:
                raise ValueError(f'Cannot read image: {path}')
            status, text = recognize_text(frame)
        elif args.game:
            import serial
            repeat_sessions(args, serial, cv2)
            return 0
        else:
            path, status, text = process_webcam(args, cv2)
        print(f'Image: {path}')
        print(f'OCR {status} ({len(text)} characters): {ascii(text)}')
        if not args.no_display:
            cv2.waitKey(0)
            cv2.destroyAllWindows()
        return 0 if status == 'ok' else 2
    except KeyboardInterrupt:
        return 0
    except (ImportError, OSError, ValueError, RuntimeError) as error:
        parser.exit(1, f'Image or OCR error: {error}\n')


if __name__ == '__main__':
    raise SystemExit(main())
