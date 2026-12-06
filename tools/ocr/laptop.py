"""Read a saved photo, or receive camera photos and return text over USB."""
import argparse
from pathlib import Path
import re
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "camera"))
from receive import receive_frame, rgb565_to_bgr

# NOT IN CURRICULUM: TrOCR model; separately approved local laptop handwriting recognition.
MODEL = "microsoft/trocr-base-handwritten"
# NOT IN CURRICULUM: pinned external model revision; approved reproducible model download.
REVISION = "eaacaf452b06415df8f10bb6fad3a4c11e609406"


def text_line(image):
    """Find one line of separated writing; explicit --crop is more reliable."""
    # NOT IN CURRICULUM: cv2 and numpy; approved laptop image preparation.
    import cv2
    import numpy as np
    # NOT IN CURRICULUM: numpy.asarray / cv2 color conversion and thresholding.
    gray = cv2.cvtColor(np.asarray(image), cv2.COLOR_RGB2GRAY)
    # NOT IN CURRICULUM: OpenCV adaptive threshold; approved laptop crop detection.
    mask = cv2.adaptiveThreshold(gray, 255, cv2.ADAPTIVE_THRESH_GAUSSIAN_C,
                                 cv2.THRESH_BINARY_INV, 31, 12)
    # NOT IN CURRICULUM: connectedComponentsWithStats; approved line detection.
    _, _, boxes, _ = cv2.connectedComponentsWithStats(mask)
    width, height = image.size
    letters = []
    for x, y, w, h, area in boxes[1:]:
        if (2 <= w < width // 2 and 6 <= h < height * 3 // 4 and area >= 6 and
                x > 0 and y > 0 and x + w < width and y + h < height):
            letters.append(tuple(map(int, (x, y, w, h))))
    if not letters:
        raise ValueError("No clear writing found. Check focus/light or use --crop X Y W H.")
    lines = []
    for box in sorted(letters, key=lambda b: b[1]):
        x, y, w, h = box
        for line in lines:
            if min(y + h, line[3]) - max(y, line[1]) >= min(h, line[3] - line[1]) / 3:
                line[0] = min(line[0], x)
                line[1] = min(line[1], y)
                line[2] = max(line[2], x + w)
                line[3] = max(line[3], y + h)
                line[4] += min(w, h)
                break
        else:
            lines.append([x, y, x + w, y + h, min(w, h)])
    left, top, right, bottom, _ = max(lines, key=lambda line: (line[4], line[2] - line[0]))
    margin = max(4, (bottom - top) // 4)
    # NOT IN CURRICULUM: Pillow Image.crop; approved local OCR input preparation.
    return image.crop((max(0, left - margin), max(0, top - margin),
                       min(width, right + margin), min(height, bottom + margin)))


def prepare_image(image, crop=None, rotation=0, light_text=False):
    if rotation not in range(4):
        raise ValueError("Invalid image rotation")
    # NOT IN CURRICULUM: Pillow image conversion/rotation; approved laptop OCR.
    image = image.convert("RGB").rotate(-90 * rotation, expand=True)
    if light_text:
        # NOT IN CURRICULUM: Pillow ImageOps.invert; approved bright-ink preparation.
        from PIL import ImageOps
        image = ImageOps.invert(image)
    if crop:
        x, y, w, h = crop
        if min(x, y) < 0 or min(w, h) < 3 or x + w > image.width or y + h > image.height:
            raise ValueError("Crop must fit inside the rotated image")
        # NOT IN CURRICULUM: Pillow Image.crop; approved explicit text-line crop.
        image = image.crop((x, y, x + w, y + h))
    # NOT IN CURRICULUM: Pillow ImageOps.autocontrast; approved local image preparation.
    from PIL import ImageOps
    return ImageOps.autocontrast(text_line(image).convert("L")).convert("RGB")


def reply_packet(request_id, text):
    if not 1 <= request_id <= 0xffffffff:
        raise ValueError("Invalid request ID")
    text = " ".join(text.split())
    if not text or len(text) > 255 or any(ord(ch) < 32 or ord(ch) > 126 for ch in text):
        raise ValueError("OCR did not return a valid English text line (maximum 255 characters)")
    return f"OCR_RESULT {request_id} {text}\n".encode("ascii")


class HandwritingReader:
    def __init__(self, offline=False):
        # NOT IN CURRICULUM: torch / transformers; explicitly approved local TrOCR inference.
        import torch
        # NOT IN CURRICULUM: transformers model/processor; approved local laptop OCR.
        from transformers import TrOCRProcessor, VisionEncoderDecoderModel
        self.torch = torch
        # NOT IN CURRICULUM: torch.set_num_threads; approved CPU inference configuration.
        torch.set_num_threads(4)
        options = {"revision": REVISION, "cache_dir": str(ROOT / "build" / "ocr-model-cache"),
                   "local_files_only": offline}
        print("Loading handwriting model on the laptop...", flush=True)
        # NOT IN CURRICULUM: TrOCRProcessor.from_pretrained; approved pinned model download/cache.
        self.processor = TrOCRProcessor.from_pretrained(MODEL, use_fast=False, **options)
        # NOT IN CURRICULUM: VisionEncoderDecoderModel.from_pretrained / eval; approved local model.
        self.model = VisionEncoderDecoderModel.from_pretrained(MODEL, **options).eval()

    def read(self, image):
        # NOT IN CURRICULUM: TrOCRProcessor image encoding; approved local OCR.
        pixels = self.processor(images=image, return_tensors="pt").pixel_values
        # NOT IN CURRICULUM: torch.inference_mode / model.generate; approved local handwriting inference.
        with self.torch.inference_mode():
            tokens = self.model.generate(pixels, max_new_tokens=64, num_beams=1)
        if int(tokens[0, -1]) != self.model.generation_config.eos_token_id:
            raise ValueError("Writing is too long for one OCR line; use a smaller crop")
        # NOT IN CURRICULUM: processor.batch_decode; approved case-preserving text decoding.
        text = self.processor.batch_decode(tokens, skip_special_tokens=True)[0]
        return reply_packet(1, text).decode("ascii").split(" ", 2)[2].rstrip("\n")


def recognize(image, reader, output, crop=None, rotation=0, light_text=False):
    output.parent.mkdir(parents=True, exist_ok=True)
    # NOT IN CURRICULUM: Pillow Image.save; approved camera evidence output.
    image.save(output)
    line = prepare_image(image, crop, rotation, light_text)
    line_path = output.with_name(output.stem + "-text-line.png")
    # NOT IN CURRICULUM: Pillow Image.save; approved OCR crop evidence output.
    line.save(line_path)
    text = reader.read(line)
    output.with_suffix(".txt").write_text(text + "\n", encoding="utf-8")
    print(f"Photo: {output.resolve()}\nOCR input: {line_path.resolve()}\nText: {text}", flush=True)
    return text


def serve(port, reader, output, crop=None):
    # NOT IN CURRICULUM: Pillow Image and serial stream; approved local USB camera workflow.
    from PIL import Image
    print("Waiting for the Pico. Close other serial monitors; press Ctrl+C to stop.", flush=True)
    while True:
        line = port.readline(1024)
        if not line:
            continue
        if len(line) >= 1024 or not line.endswith(b"\n"):
            raise ValueError("Malformed USB log/header; reconnect Pico and retry")
        if line.startswith(b"Send c after"):
            # NOT IN CURRICULUM: serial.write; approved capture-preview command.
            port.write(b"c")
            continue
        request = re.fullmatch(rb"OCR_REQUEST (\d+) ([0-3]) (\d+) (\d+) (\d+) (\d+) ([01]) ([01])\r?\n", line)
        plain_preview = line.startswith(b"ABYSSAL_RGB565 ")
        if not request and not plain_preview:
            print(line.decode("ascii", errors="replace").rstrip(), flush=True)
            continue
        request_id = int(request[1]) if request else None
        try:
            if request_id is not None and not 1 <= request_id <= 0xffffffff:
                raise ValueError("Invalid OCR request ID")
            width, height, payload = receive_frame(port, time.monotonic() + 30,
                                                  first_line=None if request else line)
            output.parent.mkdir(parents=True, exist_ok=True)
            output.with_suffix(".rgb565").write_bytes(payload)
            # NOT IN CURRICULUM: Pillow Image.frombytes; approved lossless RGB565 display conversion.
            image = Image.frombytes("RGB", (width, height), rgb565_to_bgr(payload), "raw", "BGR")
            rotation = int(request[2]) if request else 0
            frame_crop = tuple(map(int, request.groups()[2:6])) if request and int(request[5]) else None
            text = recognize(image, reader, output, crop or frame_crop, rotation,
                             bool(int(request[7])) if request else False)
            if request_id is not None:
                # NOT IN CURRICULUM: serial.write; approved request-matched OCR result return.
                port.write(reply_packet(request_id, text))
        except (ValueError, RuntimeError, TimeoutError) as error:
            print(f"Read failed: {error}", flush=True)
            if request_id is not None:
                # NOT IN CURRICULUM: serial.write; approved explicit failure response.
                port.write(f"OCR_ERROR {request_id}\n".encode("ascii"))
            if isinstance(error, TimeoutError):
                raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--image", type=Path, help="Read an existing camera photo")
    source.add_argument("--port", help="Pico USB port, for example COM3")
    parser.add_argument("--output", type=Path, default=ROOT / "output" / "ocr" / "camera-latest.png")
    parser.add_argument("--crop", nargs=4, type=int, metavar=("X", "Y", "W", "H"))
    parser.add_argument("--offline", action="store_true", help="Use cached model; never download")
    args = parser.parse_args()
    try:
        reader = HandwritingReader(args.offline)
        if args.image:
            # NOT IN CURRICULUM: Pillow Image.open; approved saved-image OCR.
            from PIL import Image
            with Image.open(args.image) as image:
                recognize(image, reader, args.output, args.crop)
        else:
            # NOT IN CURRICULUM: pyserial Serial; approved existing-cable USB transport.
            import serial
            with serial.Serial(args.port, 115200, timeout=1, write_timeout=3) as port:
                serve(port, reader, args.output, args.crop)
    except KeyboardInterrupt:
        print("Stopped.")
    except (ImportError, OSError, ValueError, RuntimeError, TimeoutError) as error:
        parser.exit(1, f"Laptop OCR failed: {error}\n")


if __name__ == "__main__":
    main()
