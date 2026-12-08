"""Feed laptop packets through the firmware reader, validator and row splitter on a host."""
import gzip
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import zlib

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "laptop/ocr"))
import ocr

ID = "0123456789ABCDEF"
CRC = 0xA0B0C0D0


class ProtocolTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.build.cleanup)
        folder = Path(cls.build.name)
        (folder / "pico").mkdir()
        (folder / "pico/stdlib.h").write_text(
            "#include <stdint.h>\nuint32_t time_us_32(void); int getchar_timeout_us(unsigned);\n")
        (folder / "pico/stdio_usb.h").write_text(
            "#include <stdbool.h>\nbool stdio_usb_connected(void);\n")
        # Replace only the clock/USB SDK calls. EOF simulates a silent port or a disconnect.
        harness = folder / "harness.c"
        harness.write_text(r"""
#include "response.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
static uint32_t now;
static bool unplug, connected = true;
uint32_t time_us_32(void) { return now; }
bool stdio_usb_connected(void) { return connected; }
int getchar_timeout_us(unsigned wait) {
    int c = getchar();
    now += wait;
    if (c == EOF && unplug) connected = false;
    return c;
}
int main(int argc, char **argv) {
    unsigned size;
    uint8_t line[RESPONSE_CAPACITY];
    char text[33], a[17], b[17];
    unplug = argc > 3;
    const char *error = read_line(line, sizeof line, &size, 30000000u);
    if (!error) error = decode_response(line, size, (const uint8_t *)argv[1],
                                         strtoul(argv[2], NULL, 16), text);
    if (error) { puts(error); return 0; }
    split_rows(text, a, b);
    printf("%s\n%s\n", a, b);
    return 0;
}
""")
        cls.runner = folder / "harness.exe"
        subprocess.run(["gcc", "-std=c11", "-Wall", "-Werror", "-I", str(folder),
                        "-I", str(ROOT / "camera_preview"), "-I", str(ROOT / "include"), str(harness),
                        str(ROOT / "camera_preview/response.c"), "-o", str(cls.runner)], check=True)

    def result(self, packet, request=ID, crc=CRC, unplug=False):
        cmd = [str(self.runner), request, f"{crc:08X}"]
        if unplug:
            cmd.append("unplug")
        return subprocess.run(cmd, input=packet, capture_output=True, check=True,
                              timeout=5).stdout.decode().splitlines()

    def test_display_rows(self):
        for text in ["aB 09", " x ", "1234567890AbCdEf", "Ab 0123456789xyz" * 2]:
            self.assertEqual(self.result(ocr.response_packet(ID, CRC, "ok", text)),
                             [text[:16], text[16:]])

    def test_rejected_ocr(self):
        for status, text, error in [("empty", "", "Read failed"), ("low confidence", "Maybe", "Read failed"),
                                    ("ok", "x"*33, "Text too long"), ("ok", "x?", "Read failed")]:
            packet = ocr.response_packet(ID, CRC, status, text)
            self.assertIn(b"|00||", packet)
            self.assertEqual(self.result(packet), [error])

    def test_bad_data(self):
        good = ocr.response_packet(ID, CRC, "ok", "Ab3")
        self.assertEqual(self.result(good.replace(b"Ab3", b"Ab4")), ["Invalid reply"])
        for fields in ["OK|01|?", "OK|03|aa", "OK|00|", "FAIL|01|A", "BAD|00|"]:
            prefix = f"OCR1|{ID}|{CRC:08X}|{fields}|".encode()
            self.assertEqual(self.result(prefix + f"{zlib.crc32(prefix):08X}\n".encode()), ["Invalid reply"])
        self.assertEqual(self.result(b"x"*100+b"\n"), ["Invalid reply"])

    def test_timeout_disconnect_and_stale(self):
        good = ocr.response_packet(ID, CRC, "ok", "Ab3")
        self.assertEqual(self.result(good[:-1]), ["USB timeout"])
        self.assertEqual(self.result(good[:22], unplug=True), ["USB disconnected"])
        self.assertEqual(self.result(good, request="F"*16), ["Wrong frame"])
        self.assertEqual(self.result(good, crc=0), ["Wrong frame"])

    def test_real_ocr_over_simulated_port(self):
        fixture = ROOT / "tests/OCR_Test/fixtures/camera-ocr-white-paper-4.rgb565.gz"
        raw = gzip.decompress(fixture.read_bytes())
        checksum = zlib.crc32(raw)
        header = f"ABYSSAL_RGB565 1 320 240 {len(raw)} {checksum:08X}\n"
        incoming = io.BytesIO(b"Send c after checking wiring. OCR1 supported.\n" +
                              header.encode() + raw + b"\nEND_RGB565\n")
        sent = []
        with tempfile.TemporaryDirectory() as temp, patch.object(ocr, "CAPTURES", Path(temp)), \
                patch.object(sys, "argv", ["ocr.py", "--no-display"]), patch("serial.Serial") as serial:
            port = serial.return_value.__enter__.return_value
            port.read.side_effect = incoming.read
            def send(packet):
                serial.return_value.__exit__.assert_not_called()
                sent.append(packet)
                return len(packet)
            port.write.side_effect = send
            self.assertEqual(ocr.main(), 0)
        self.assertEqual(len(sent), 2)
        self.assertRegex(sent[0], rb"^C [A-F0-9]{16}\n$")
        self.assertEqual(self.result(sent[1], sent[0][2:-1].decode(), checksum), ["HELLO 123", ""])


if __name__ == "__main__":
    unittest.main()
