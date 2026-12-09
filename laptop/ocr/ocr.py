"""Read text from a saved image or a verified USB camera frame."""
import argparse
from datetime import datetime
from pathlib import Path
import re
import secrets
import shutil
import struct
import time
import zlib


def read_exact(stream, count, deadline):
    result = bytearray()
    while len(result) < count:
        if time.monotonic() > deadline:
            raise TimeoutError('Image receive deadline expired')
        block = stream.read(count - len(result))
        if not block:
            raise TimeoutError('Serial read timed out or image was truncated')
        result.extend(block)
    return bytes(result)


def receive_frame(stream, deadline, log=print, on_ready=None, on_ocr_ready=None):
    while time.monotonic() < deadline:
        line = bytearray()
        while not line.endswith(b'\n'):
            line.extend(read_exact(stream, 1, deadline))
            if len(line) > 512:
                raise ValueError('Oversized header; wrong firmware or serial stream')
        if line.startswith(b'ERROR'):
            raise RuntimeError(line.decode('ascii', errors='replace').strip())
        match = re.fullmatch(rb'ABYSSAL_RGB565 1 (\d+) (\d+) (\d+) ([0-9A-Fa-f]{8})\r?\n', line)
        if match:
            width, height, size = map(int, match.groups()[:3])
            if (width, height, size) not in ((160, 120, 38400), (320, 240, 153600)):
                raise ValueError('Unexpected dimensions/length; refusing malformed frame')
            payload = read_exact(stream, size, deadline)
            if zlib.crc32(payload) != int(match[4], 16):
                raise ValueError('CRC32 mismatch; image was not saved')
            if read_exact(stream, 12, deadline) != b'\nEND_RGB565\n':
                raise ValueError('Invalid frame trailer')
            return width, height, payload
        text = line.decode('ascii', errors='replace').strip()
        if text:
            log(text)
        if text.startswith('Send c after'):
            if on_ocr_ready and text.endswith('OCR1 supported.'):
                on_ocr_ready()
            elif on_ready:
                on_ready()
    raise TimeoutError('No image header received')


def rgb565_to_bgr(payload, byte_order='big'):
    if len(payload) % 2:
        raise ValueError('RGB565 payload has an odd byte count')
    result = bytearray(len(payload) // 2 * 3)
    for i, (pixel,) in enumerate(struct.iter_unpack('>H' if byte_order == 'big' else '<H', payload)):
        result[i*3:i*3+3] = bytes(((pixel & 31) * 255 // 31,
                                 ((pixel >> 5) & 63) * 255 // 63,
                                 ((pixel >> 11) & 31) * 255 // 31))
    return bytes(result)


CAPTURES = Path(__file__).resolve().parents[2] / 'captures'


def save_capture(payload, png_bytes, output=None):
    """Reserve both filenames exclusively so an existing file is never replaced."""
    root = CAPTURES.resolve()
    if output is None:
        output = Path(datetime.now().strftime('capture-%Y%m%d-%H%M%S-%f.png'))
    target = (root / output).resolve()
    if root not in target.parents or target.suffix.lower() != '.png':
        raise ValueError('Output must be a .png path inside captures/')
    target.parent.mkdir(parents=True, exist_ok=True)

    suffix = 0
    while True:
        png = target if suffix == 0 else target.with_name(f'{target.stem}-{suffix}.png')
        raw = png.with_suffix('.rgb565')
        created = []
        try:
            with png.open('xb') as image:
                created.append(png)
                with raw.open('xb') as frame:
                    created.append(raw)
                    frame.write(payload)
                    image.write(png_bytes)
            return png, raw
        except OSError as error:
            for path in created:
                path.unlink()
            if not isinstance(error, FileExistsError):
                raise
            suffix += 1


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


def recognize_text(bgr):
    """Return the display status and complete one-line text from image pixels."""
    import cv2
    import pytesseract

    # WinGet's default installation can be used before PATH is refreshed.
    installed = Path(r'C:\Program Files\Tesseract-OCR\tesseract.exe')
    if not shutil.which('tesseract') and installed.is_file():
        pytesseract.pytesseract.tesseract_cmd = str(installed)
    gray = cv2.cvtColor(bgr, cv2.COLOR_BGR2GRAY)
    result = pytesseract.image_to_data(gray, lang='eng', config='--psm 11',
                                       output_type=pytesseract.Output.DICT, timeout=20)
    words = [(word, float(score)) for word, score in zip(result['text'], result['conf'])
             if word.strip()]
    text = ' '.join(word for word, score in words)
    if not text:
        return 'empty', ''
    if len(text) > 32:
        return 'overflow', text
    if not re.fullmatch(r'[A-Za-z0-9 ]+', text):
        return 'unsupported characters', text
    if any(score < 50 for word, score in words):
        return 'low confidence', text
    return 'ok', text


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
        byte = read_exact(port, 1, deadline)[0]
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


def process_frame(args, cv2, np, width, height, payload):
    """Existing saving/display/recognition path, shared by both CLI modes."""
    bgr = np.frombuffer(rgb565_to_bgr(payload, args.byte_order), dtype=np.uint8).reshape(height, width, 3)
    ok, encoded = cv2.imencode('.png', bgr)
    if not ok:
        raise OSError('OpenCV failed to encode image')
    png_path, raw_path = save_capture(payload, encoded, args.output)
    print(f'Saved {width}x{height} PNG: {png_path}')
    print(f'Raw sensor bytes (CRC32 verified): {raw_path}')
    if not args.no_display:
        cv2.namedWindow('Abyssal Balance - OV7670', cv2.WINDOW_NORMAL)
        cv2.imshow('Abyssal Balance - OV7670', bgr)
        cv2.waitKey(1)
    status, text = recognize_text(bgr)
    return png_path, status, text


def repeat_sessions(args, serial, cv2, np):
    """Wait for a correct game submission or an operator-authorized capture."""
    port = None
    previous = ('', '')
    try:
        while True:
            if not args.game:
                try:
                    answer = input('Enter to authorize a NEW capture, or q to quit: ')
                except EOFError:
                    break
                if answer.strip().lower() == 'q':
                    break
                if answer.strip():
                    continue
            try:
                if port is None:
                    port = serial.Serial(args.port, 115200, timeout=60, write_timeout=3)
                    port.dtr = True
                    if args.game:
                        print('Waiting for a correct submission on the Pico.')
                if args.game:
                    try:
                        wait_control(port, b'REWARD1', time.monotonic() + 60)
                    except TimeoutError:
                        continue
                sync_id = secrets.token_hex(8).upper()
                request_id = secrets.token_hex(8).upper()
                if sync_id in previous or request_id in previous or sync_id == request_id:
                    print('Random ID collision; start a new round or authorize another capture.')
                    continue
                previous = (sync_id, request_id)
                deadline = time.monotonic()+120
                synchronize(port, sync_id, request_id, deadline)
                width, height, payload = receive_frame(port, deadline)
                status, text = 'failed', ''
                try:
                    png_path, status, text = process_frame(args, cv2, np, width, height, payload)
                    print(f'Image: {png_path}')
                finally:
                    write_message(port, response_packet(request_id,zlib.crc32(payload),status,text))
                print(f'OCR {status} ({len(text)} characters): {ascii(text)}')
            except (OSError, ValueError, RuntimeError, cv2.error) as error:
                print(f'Session cancelled/failed: {error}. No automatic retry.')
                if port is not None:
                    port.close()
                    port = None
    finally:
        if port is not None:
            port.close()
        if not args.no_display:
            cv2.destroyAllWindows()
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group()
    source.add_argument('--port', default='COM3')
    source.add_argument('--generate', metavar='TEXT', help='Save a synthetic PNG in captures/test-images/')
    source.add_argument('--image', type=Path, help='Read an existing image offline')
    parser.add_argument('--output', type=Path, help='Optional PNG path relative to captures/; collisions get a numeric suffix')
    parser.add_argument('--byte-order', choices=('big', 'little'), default='big',
                        help='Default big; verify pixel alignment and colors using known objects')
    parser.add_argument('--no-display', action='store_true')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--repeat', action='store_true', help='Acknowledged sessions; authorize each capture interactively')
    mode.add_argument('--game', action='store_true', help='Wait for correct Pico submissions and process their rewards')
    parser.add_argument('--color-bars', action='store_true', help='Capture the sensor internal pattern, not a photo')
    args = parser.parse_args()
    if (args.repeat or args.game) and (args.image or args.generate is not None or args.color_bars):
        parser.error("--repeat and --game require live camera sessions")
    try:
        import serial
        import cv2
        import numpy as np
    except ImportError as error:
        parser.exit(1, f'Missing dependency: {error}. Install requirements.txt in your camera venv.\n')
    try:
        if args.generate is not None:
            print(f'Saved synthetic image: {generate_test_image(args.generate)}')
            return 0
        if args.image:
            png_path = args.image.resolve()
            bgr = cv2.imread(str(png_path))
            if bgr is None:
                raise ValueError(f'Cannot read image: {png_path}')
            status, text = recognize_text(bgr)
        else:
            print('Keep pump supply OFF. Verify shared I2C levels before using the LCD.')
            if args.repeat or args.game:
                return repeat_sessions(args,serial,cv2,np)
            request_id = None
            with serial.Serial(args.port, 115200, timeout=60, write_timeout=3) as port:
                port.dtr = True

                def request_result():
                    nonlocal request_id
                    request_id = secrets.token_hex(8).upper()
                    write_message(port, f'C {request_id}\n'.encode('ascii'))

                command = b't' if args.color_bars else b'c'
                width, height, payload = receive_frame(
                    port, time.monotonic()+120, on_ready=lambda: write_message(port, command),
                    on_ocr_ready=None if args.color_bars else request_result)
                status, text = 'failed', ''
                try:
                    png_path, status, text = process_frame(args,cv2,np,width,height,payload)
                finally:
                    if request_id is not None:
                        print(f'OCR diagnostic ({status}): {ascii(text)}')
                        write_message(port, response_packet(request_id, zlib.crc32(payload), status, text))
        print(f'Image: {png_path}')
        print(f'OCR {status} ({len(text)} characters): {ascii(text)}')
        if not args.image and not args.no_display:
            cv2.waitKey(0)
            cv2.destroyAllWindows()
        return 0 if status == 'ok' else 2
    except (ImportError, OSError, ValueError, RuntimeError, cv2.error) as error:
        parser.exit(1, f'Image or OCR error: {error}\n')


if __name__ == '__main__':
    raise SystemExit(main())
