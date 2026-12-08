"""Exercise the actual shared sender against a byte-recording USB stdio fake."""
import io
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "laptop/ocr"))
import ocr

HARNESS = r'''#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "CameraTransport.h"
uint32_t time_us_32(void) { return 0; }
int getchar_timeout_us(unsigned wait) { (void)wait; return -1; }
static const char *mode;
static unsigned attempted, writes, cutoff;
static uint8_t pixels[CAMERA_FRAME_BYTES];
bool stdio_usb_connected(void) {
    return strcmp(mode,"disconnect") != 0 || attempted < cutoff;
}
static bool service(void *context) {
    unsigned *limit = context;
    return strcmp(mode,"cancel") != 0 || attempted < *limit;
}
int stdio_put_string(const char *data, int length, bool newline, bool translate) {
    if (newline || translate || length <= 0 || length > 256) { exit(10); }
    ++writes;
    bool payload = length == 256;
    if (strcmp(mode,"drop") == 0 && writes == 2) {
        /* Model SDK data loss while still returning the requested length. */
    } else if (strcmp(mode,"corrupt") == 0 && writes == 2) {
        fputc((unsigned char)data[0] ^ 1u,stdout);
        fwrite(data+1,1,(size_t)length-1,stdout);
    } else {
        fwrite(data,1,(size_t)length,stdout);
    }
    if (payload) { attempted += (unsigned)length; }
    return length;
}
static void send(CameraFrame *frame, bool serviced) {
    uint32_t crc = 999;
    AppStatus status = camera_transport_send_frame(frame,&crc,serviced ? service : NULL,&cutoff);
    fprintf(stderr,"status=%d crc=%08lX writes=%u\n",status,(unsigned long)crc,writes);
}
int main(int argc, char **argv) {
#ifdef _WIN32
    _setmode(1,_O_BINARY);
#endif
    if (argc < 3) { return 2; }
    mode = argv[1]; cutoff = (unsigned)strtoul(argv[2],NULL,10);
    for (unsigned i = 0; i < sizeof pixels; ++i) { pixels[i] = (uint8_t)i; }
    const char marker[] = "\nEND_RGB565\n";
    for (unsigned i = 0; i < sizeof marker-1; ++i) { pixels[100+i] = (uint8_t)marker[i]; }
    CameraFrame frame = {pixels,CAMERA_FRAME_BYTES,CAMERA_FRAME_WIDTH,CAMERA_FRAME_HEIGHT};
    if (strcmp(mode,"invalid") == 0) { --frame.length; }
    send(&frame,strcmp(mode,"plain") != 0);
    if (argc > 3) {
        /* A separate caller-authorized invocation, not an automatic retry. */
        attempted = writes = 0; mode = "success";
        send(&frame,true);
    }
    return 0;
}
'''


class SharedTransportTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.build = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.build.cleanup)
        folder = Path(cls.build.name)
        (folder / "pico").mkdir()
        (folder / "pico/stdlib.h").write_text(
            "#include <stdbool.h>\n#include <stdint.h>\nuint32_t time_us_32(void); int getchar_timeout_us(unsigned);\nint stdio_put_string(const char *, int, bool, bool);\n")
        (folder / "pico/stdio_usb.h").write_text(
            "#include <stdbool.h>\nbool stdio_usb_connected(void);\n")
        harness = folder / "transport.c"
        harness.write_text(HARNESS)
        cls.runner = folder / "transport.exe"
        subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-I", str(folder), "-I", str(ROOT / "include"),
                        "-I", str(ROOT / "drivers/camera"), str(harness),
                        str(ROOT / "drivers/camera/CameraTransport.c"), str(ROOT / "camera_preview/response.c"),
                        "-o", str(cls.runner)], check=True)
        payload = bytearray(bytes(range(256)) * 600)
        payload[100:112] = b"\nEND_RGB565\n"
        cls.payload = bytes(payload)
        cls.crc = zlib.crc32(cls.payload)
        cls.header = f"ABYSSAL_RGB565 1 320 240 153600 {cls.crc:08X}\n".encode()
        cls.frame = cls.header + cls.payload + b"\nEND_RGB565\n"

    def run_sender(self, mode="success", cutoff=0, second=False):
        command = [str(self.runner), mode, str(cutoff)]
        if second:
            command.append("independently-authorized")
        result = subprocess.run(command, capture_output=True, check=True)
        statuses = [(int(s), int(c,16), int(w)) for s,c,w in re.findall(
            rb"status=(\d+) crc=([0-9A-F]{8}) writes=(\d+)", result.stderr)]
        self.assertEqual(len(statuses),2 if second else 1)
        return result.stdout, statuses

    def receive(self, wire):
        return ocr.receive_frame(io.BytesIO(wire), time.monotonic()+5, log=lambda _: None)

    def test_exact_legacy_frame_with_and_without_service(self):
        for mode in ("success", "plain"):
            with self.subTest(mode=mode):
                wire, statuses = self.run_sender(mode)
                self.assertEqual(wire,self.frame)
                self.assertEqual(statuses,[(0,self.crc,601)])
                self.assertEqual(self.receive(wire),(320,240,self.payload))

    def test_cancellation_at_payload_boundaries(self):
        for offset in (0,256,512,76800,153344,153600):
            with self.subTest(offset=offset):
                wire, statuses = self.run_sender("cancel",offset)
                self.assertEqual(wire,b"" if offset == 0 else self.header+self.payload[:offset])
                self.assertEqual(statuses,[(4,0,offset//256)])
                with self.assertRaises((TimeoutError,ValueError)):
                    self.receive(wire)

    def test_disconnect_at_payload_boundaries(self):
        for offset in (0,256,76800,153600):
            with self.subTest(offset=offset):
                wire, statuses = self.run_sender("disconnect",offset)
                self.assertEqual(wire,b"" if offset == 0 else self.header+self.payload[:offset])
                self.assertEqual(statuses,[(2,0,offset//256)])
                with self.assertRaises((TimeoutError,ValueError)):
                    self.receive(wire)

    def test_invalid_frame_emits_nothing(self):
        wire, statuses = self.run_sender("invalid")
        self.assertEqual((wire,statuses),(b"",[(1,0,0)]))

    def test_silent_loss_and_corruption_require_receiver_validation(self):
        for mode in ("drop","corrupt"):
            with self.subTest(mode=mode):
                wire, statuses = self.run_sender(mode)
                self.assertEqual(statuses,[(0,self.crc,601)])
                with self.assertRaises((TimeoutError,ValueError)):
                    self.receive(wire)

    def test_two_independent_successful_invocations(self):
        wire, statuses = self.run_sender(second=True)
        self.assertEqual(wire,self.frame+self.frame)
        self.assertEqual(statuses,[(0,self.crc,601)]*2)

    def test_no_sender_state_survives_cancel_or_disconnect(self):
        for mode in ("cancel","disconnect"):
            with self.subTest(mode=mode):
                wire, statuses = self.run_sender(mode,512,second=True)
                # Test-only known boundary: stream resynchronization is Part B.
                prefix = self.header+self.payload[:512]
                self.assertEqual(wire,prefix+self.frame)
                self.assertEqual(statuses[0][1],0)
                self.assertEqual(statuses[1],(0,self.crc,601))
                self.assertEqual(self.receive(wire[len(prefix):]),(320,240,self.payload))


if __name__ == "__main__":
    unittest.main()
