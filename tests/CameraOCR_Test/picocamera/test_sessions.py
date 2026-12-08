"""Bounded handshake, real preview coordination and repeated laptop regressions."""
import contextlib
import io
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace
import unittest
from unittest.mock import patch
import zlib

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT / 'laptop/ocr'))
import ocr

S = '0123456789ABCDEF'
R = 'FEDCBA9876543210'
S2 = '1111222233334444'
R2 = 'AAAABBBBCCCCDDDD'
CRC = 0x12345678

PROTOCOL = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "CameraTransport.h"
#include "response.h"
bool stdio_usb_connected(void) { return true; }
uint32_t time_us_32(void) { return 0; }
int getchar_timeout_us(unsigned wait) { (void)wait; return -1; }
int stdio_put_string(const char *s,int n,bool a,bool b) { (void)s;(void)a;(void)b;return n; }
int main(void) {
    CameraTransport transport;
    camera_transport_init(&transport);
    char line[256], text[33];
    while (fgets(line,sizeof line,stdin)) {
        unsigned n = (unsigned)strlen(line);
        if (n && line[n-1]=='\n') { --n; }
        if (line[0]=='!') { camera_transport_cancel(&transport); }
        else if (line[0]=='@') { (void)camera_transport_timed_out(&transport,99,10); }
        else if (line[0]=='#') { camera_transport_await_reply(&transport,0x12345678u,1); }
        else if (line[0]=='?') {
            const char *error = camera_transport_reply(&transport,(uint8_t *)line+1,n-1,text);
            printf("REPLY %s\n",error ? error : text);
        } else { (void)camera_transport_command(&transport,(uint8_t *)line,n,0,true); }
        printf("STATE %d %s %s\n",transport.state,transport.sync_id,transport.request_id);
    }
    return 0;
}
"""

PREVIEW = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif
#include "Camera.h"
#include "Buttons.h"
#include "Pump.h"
#include "UV_LED.h"
#include "LCD1602.h"
static char input[16384];
static unsigned cursor, input_size, captures, releases, payload, cutoff;
static uint32_t ticks;
static bool initialized, held, reset_done, pump, uv;
static const char *scenario;
static unsigned reset_reads, disconnected;
static uint8_t pixels[CAMERA_FRAME_BYTES];
static void done(void) {
    fprintf(stderr,"CAPTURES=%u RELEASES=%u HELD=%d PUMP=%d UV=%d\n",captures,releases,held,pump,uv);
    exit(held || pump || uv ? 20 : 0);
}
void stdio_init_all(void) {}
void stdio_flush(void) { fflush(stdout); }
void sleep_ms(uint32_t delay) { if (delay==100) { done(); } ticks += delay*1000; }
uint32_t time_us_32(void) { ticks += 1000; return ticks; }
bool stdio_usb_connected(void) {
    if (disconnected) { --disconnected; return false; }
    return true;
}
int getchar_timeout_us(unsigned wait) {
    ticks += wait;
    if (wait == 0 && !(held && strcmp(scenario,"resync")==0 && payload>=cutoff && !reset_done)) { return -1; }
    if (cursor >= input_size) { if (wait) { done(); } return -1; }
    if (input[cursor]=='!') {
        if (strncmp(input+cursor,"!RESET\n",7)==0) { reset_reads=1; cursor+=7; return -1; }
        if (strncmp(input+cursor,"!DISCONNECT\n",12)==0) { disconnected=1; cursor+=12; return -1; }
    }
    int byte=(unsigned char)input[cursor++];
    if (wait==0 && byte==10) { reset_done=true; }
    return byte;
}
int stdio_put_string(const char *data,int length,bool a,bool b) {
    if (a || b || !held || pump || uv) { exit(21); }
    fwrite(data,1,(size_t)length,stdout);
    if (length==256) { payload+=(unsigned)length; }
    return length;
}
AppStatus pump_init(void) { pump=false; return APP_OK; }
void pump_stop(void) { pump=false; }
AppStatus uv_led_init(void) { uv=false; return APP_OK; }
AppStatus uv_led_set(bool value) { if (value) { exit(22); } uv=value; return APP_OK; }
AppStatus buttons_init(void) { return APP_OK; }
AppStatus buttons_poll(ButtonEvents *events) {
    events->submit_pressed=false;
    events->reset_pressed=reset_reads!=0;
    if (reset_reads) { --reset_reads; }
    if (held && strcmp(scenario,"cancel")==0 && payload>=cutoff && !reset_done) {
        events->reset_pressed=true; reset_done=true;
    }
    return APP_OK;
}
AppStatus lcd1602_init(void) { return APP_OK; }
AppStatus lcd1602_show_lines(const char *a,const char *b) { (void)a;(void)b;return APP_OK; }
AppStatus camera_init(void) { initialized=true; return APP_OK; }
void camera_release_frame(void) { if (held) { ++releases; } held=false; }
void camera_deinit(void) { camera_release_frame(); initialized=false; }
AppStatus camera_capture(void) {
    if (!initialized) { return APP_NOT_READY; }
    if (held) { exit(23); }
    ++captures; held=true; payload=0; return APP_OK;
}
AppStatus camera_get_frame(CameraFrame *frame) {
    if (!frame) { return APP_ERROR; }
    frame->data=NULL;
    if (!held) { return APP_NOT_READY; }
    frame->data=pixels; frame->length=sizeof pixels;
    frame->width=CAMERA_FRAME_WIDTH; frame->height=CAMERA_FRAME_HEIGHT;
    return APP_OK;
}
AppStatus camera_set_color_bars(bool value) { (void)value; return APP_OK; }
AppStatus camera_get_diagnostics(CameraDiagnostics *d) {
    d->bytes_received=CAMERA_FRAME_BYTES;d->frame_starts=1;d->frame_ends=1;d->observed_rows=240;d->capture_status=0;
    return APP_OK;
}
#define main preview_entry
#include "PREVIEW_PATH"
#undef main
int main(int argc,char **argv) {
#ifdef _WIN32
    _setmode(1,_O_BINARY);
#endif
    scenario=argc>1 ? argv[1] : "normal";
    cutoff=argc>2 ? (unsigned)strtoul(argv[2],NULL,10) : 512;
    input_size=(unsigned)fread(input,1,sizeof input-1,stdin);
    for (unsigned i=0;i<sizeof pixels;++i) { pixels[i]=(uint8_t)i; }
    preview_entry();
    return 0;
}
"""

class FirmwareSessions(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp=tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp.cleanup)
        folder=Path(cls.temp.name)
        (folder/'pico').mkdir()
        (folder/'pico/stdlib.h').write_text(
            '#include <stdint.h>\n#include <stdbool.h>\nuint32_t time_us_32(void);\n'
            'int getchar_timeout_us(unsigned); int stdio_put_string(const char *,int,bool,bool);\n'
            'void stdio_init_all(void); void stdio_flush(void); void sleep_ms(uint32_t);\n')
        (folder/'pico/stdio_usb.h').write_text('#include <stdbool.h>\nbool stdio_usb_connected(void);\n')
        cls.protocol=folder/'protocol.exe'
        cls.preview=folder/'preview.exe'
        includes=[folder,ROOT/'include',ROOT/'drivers/camera',ROOT/'camera_preview']
        includes += [ROOT/'drivers'/p for p in ('buttons','motor','uv','display')]
        for name, source, target in [('protocol',PROTOCOL,cls.protocol),('preview',PREVIEW,cls.preview)]:
            path=folder/f'{name}.c'
            path.write_text(source.replace('PREVIEW_PATH',(ROOT/'camera_preview/main.c').as_posix()))
            command=['gcc','-std=c11','-Wall','-Wextra','-Werror']
            for include in includes:
                command += ['-I',str(include)]
            subprocess.run(command+[str(path),str(ROOT/'drivers/camera/CameraTransport.c'),
                str(ROOT/'camera_preview/response.c'),'-o',str(target)],check=True)
        cls.payload=bytes(range(256))*600
        cls.crc=zlib.crc32(cls.payload)
        cls.frame=f'ABYSSAL_RGB565 1 320 240 153600 {cls.crc:08X}\n'.encode()+cls.payload+b'\nEND_RGB565\n'

    def protocol_run(self, lines):
        result=subprocess.run([str(self.protocol)],input=('\n'.join(lines)+'\n').encode(),capture_output=True,check=True,timeout=10)
        states=[int(n) for n in re.findall(rb'^STATE (\d+)',result.stdout,re.M)]
        return states,result.stdout

    def handshake(self,s=S,r=R):
        return [f'SYNC1 {s}',f'ARM1 {s} {r}',f'C {r}']

    def test_order_ids_duplicates_and_stale_commands(self):
        states,out=self.protocol_run([f'C {R}',f'ARM1 {S} {R}',f'SYNC1 {S}',
            f'ARM1 {S2} {R}',f'ARM1 {S} {R}',f'C {R2}',f'C {R}',f'C {R}'])
        self.assertEqual(states,[0,0,1,1,2,2,3,3])
        self.assertEqual(out.count(f'SYNC_ACK1 {S}'.encode()),1)
        self.assertEqual(out.count(f'READY1 {S} {R}'.encode()),1)

    def test_reset_timeout_disconnect_invalidate_both_ids(self):
        for count in (1,2,3):
            for interrupt in ('!RESET','!DISCONNECT','@TIMEOUT'):
                with self.subTest(count=count,interrupt=interrupt):
                    states,out=self.protocol_run(self.handshake()[:count]+[interrupt,f'C {R}',f'ARM1 {S} {R}'])
                    self.assertEqual(states[-3:],[0,0,0])
                    self.assertIn(b'STATE 0  \n',out.replace(b'\r\n',b'\n'))

    def test_old_handshake_ids_and_identical_ids_cannot_rearm(self):
        states,out=self.protocol_run(self.handshake()+['!RESET',f'SYNC1 {S}',
            f'ARM1 {S} {R}',f'C {R}',f'SYNC1 {S2}',f'ARM1 {S2} {S2}',f'ARM1 {S2} {R2}'])
        self.assertEqual(states,[1,2,3,0,0,0,0,1,1,2])

    def test_reply_binding_and_two_sessions(self):
        wrong=ocr.response_packet(R2,CRC,'ok','Old').decode().strip()
        right=ocr.response_packet(R,CRC,'ok','aB 0123456789 Xyz').decode().strip()
        states,out=self.protocol_run(self.handshake()+['#FRAME','?'+wrong,'?'+right]+self.handshake(S2,R2))
        self.assertEqual(states,[1,2,3,4,4,0,1,2,3])
        self.assertIn(b'REPLY Wrong frame',out)
        self.assertIn(b'REPLY aB 0123456789 Xyz',out)

    def test_cancelled_reply_cannot_complete_next_session(self):
        old=ocr.response_packet(R,CRC,'ok','OLD').decode().strip()
        states,out=self.protocol_run(self.handshake()+['!RESET','?'+old]+self.handshake(S2,R2)+['#FRAME','?'+old])
        self.assertEqual(states,[1,2,3,0,0,1,2,3,4,4])
        self.assertIn(b'REPLY Unexpected reply',out)
        self.assertIn(b'REPLY Wrong frame',out)

    def preview_run(self,lines,scenario='normal',offset=512):
        return subprocess.run([str(self.preview),scenario,str(offset)],input=('\n'.join(lines)+'\n').encode(),
            capture_output=True,check=True,timeout=10)

    def test_actual_preview_two_captures_and_legacy_commands(self):
        reply=ocr.response_packet(R,self.crc,'ok','First').decode().strip()
        reply2=ocr.response_packet(R2,self.crc,'ok','aB 09').decode().strip()
        result=self.preview_run(self.handshake()+[reply]+self.handshake(S2,R2)+[reply2])
        self.assertEqual(result.stdout.count(self.frame),2)
        self.assertIn(b'CAPTURES=2 RELEASES=2 HELD=0 PUMP=0 UV=0',result.stderr)
        # Legacy capture-only diagnostics remain available only before session mode.
        for command in ('c','t'):
            result=self.preview_run([command])
            self.assertIn(self.frame,result.stdout)
            self.assertIn(b'CAPTURES=2 RELEASES=2 HELD=0 PUMP=0 UV=0',result.stderr)

    def test_actual_preview_cancel_and_resynchronize_after_release(self):
        for offset in (256,512,76800,153600):
            with self.subTest(offset=offset):
                reply=ocr.response_packet(R2,self.crc,'ok','New').decode().strip()
                result=self.preview_run(self.handshake()+self.handshake(S2,R2)+[reply],'resync',offset)
                header=self.frame.split(b'\n',1)[0]+b'\n'
                self.assertIn(header+self.payload[:offset]+f'\nSYNC_ACK1 {S2}\n'.encode(),result.stdout)
                self.assertEqual(result.stdout.count(self.frame),1)
                self.assertIn(b'CAPTURES=2 RELEASES=2 HELD=0 PUMP=0 UV=0',result.stderr)

    def test_actual_preview_button_reset_at_payload_boundaries(self):
        for offset in (0,256,512,76800,153600):
            with self.subTest(offset=offset):
                result=self.preview_run(self.handshake()+self.handshake(S2,R2),'cancel',offset)
                self.assertEqual(result.stdout.count(self.frame),1)
                self.assertIn(b'CAPTURES=2 RELEASES=2 HELD=0 PUMP=0 UV=0',result.stderr)
                if offset:
                    header=self.frame.split(b'\n',1)[0]+b'\n'
                    self.assertIn(header+self.payload[:offset]+f'\nSYNC_ACK1 {S2}\n'.encode(),result.stdout)

    def test_actual_preview_reset_and_reconnect(self):
        for interruption in ('!RESET','!DISCONNECT'):
            for count in (1,2):
                with self.subTest(interruption=interruption,count=count):
                    result=self.preview_run(self.handshake()[:count]+[interruption]+self.handshake(S2,R2))
                    self.assertEqual(result.stdout.count(self.frame),1)
                    self.assertIn(b'HELD=0 PUMP=0 UV=0',result.stderr)


class ScriptedPort:
    def __init__(self, stale=b'', corrupt=False):
        self.pending=bytearray(stale)
        self.writes=[]
        self.clears=0
        self.closed=False
        self.dtr=False
        self.corrupt=corrupt
        self.request=None
        self.payload=bytes(range(256))*150
    def reset_input_buffer(self):
        self.clears+=1
        self.pending.clear()
    def write(self,packet):
        self.writes.append(packet)
        parts=packet.strip().split()
        if parts[0]==b'SYNC1':
            self.pending.extend(b'\x00'*1000+b'\nSYNC_ACK1 '+b'0'*16+b'\nSYNC_ACK1 '+parts[1]+b'\n')
        elif parts[0]==b'ARM1':
            self.pending.extend(b'READY1 '+parts[1]+b' '+b'0'*16+b'\nREADY1 '+parts[1]+b' '+parts[2]+b'\n')
        elif parts[0]==b'C':
            self.request=parts[1]
            crc=zlib.crc32(self.payload) ^ int(self.corrupt)
            self.pending.extend(f'ABYSSAL_RGB565 1 160 120 38400 {crc:08X}\n'.encode()+self.payload+b'\nEND_RGB565\n')
        return len(packet)
    def read(self,count):
        data=bytes(self.pending[:count]);del self.pending[:count];return data
    def close(self):
        self.closed=True


class LaptopSessions(unittest.TestCase):
    def test_matching_acknowledgments_and_one_clear_only(self):
        port=ScriptedPort(b'old frame leftovers')
        ocr.synchronize(port,S,R,time.monotonic()+5)
        self.assertEqual(port.clears,1)
        self.assertEqual(port.writes,[f'\nSYNC1 {S}\n'.encode(),f'ARM1 {S} {R}\n'.encode(),f'C {R}\n'.encode()])
        self.assertEqual(ocr.receive_frame(port,time.monotonic()+5,log=lambda _:None),(160,120,port.payload))

    def test_lost_truncated_ack_never_sends_capture(self):
        for reply in (b'',b'SYNC_ACK1 '+S.encode(),f'SYNC_ACK1 {S2}\n'.encode()):
            port=ScriptedPort()
            def write(packet):
                port.writes.append(packet);port.pending.extend(reply);return len(packet)
            port.write=write
            with self.assertRaises(TimeoutError):
                ocr.synchronize(port,S,R,time.monotonic()+1)
            self.assertEqual(len(port.writes),1)

    def test_game_submission_starts_one_capture_without_keyboard_input(self):
        port = ScriptedPort(b'REWARD1\n')
        args = SimpleNamespace(port='MOCK', no_display=True, game=True)
        serial = SimpleNamespace(Serial=lambda *a, **k: port)
        cv2 = SimpleNamespace(error=RuntimeError)
        wait_control = ocr.wait_control
        reward_notices = 0

        def wait_then_exit(stream, expected, deadline):
            nonlocal reward_notices
            if expected == b'REWARD1':
                reward_notices += 1
                if reward_notices == 2:
                    raise KeyboardInterrupt
            return wait_control(stream, expected, deadline)

        with patch.object(ocr, 'wait_control', side_effect=wait_then_exit), \
             patch.object(ocr, 'process_frame', return_value=('mock.png', 'ok', 'WATER')), \
             patch('builtins.input', side_effect=AssertionError('Unexpected keyboard prompt')), \
             contextlib.redirect_stdout(io.StringIO()), self.assertRaises(KeyboardInterrupt):
            ocr.repeat_sessions(args, serial, cv2, None)
        self.assertEqual(sum(line.startswith(b'C ') for line in port.writes), 1)
        self.assertEqual(sum(line.startswith(b'OCR1|') for line in port.writes), 1)
        self.assertTrue(port.closed)

    def test_two_successes_in_one_process_and_no_overwritten_captures(self):
        port=ScriptedPort()
        args=SimpleNamespace(port='MOCK',no_display=True,byte_order='big',output=Path('scene.png'),game=False)
        serial=SimpleNamespace(Serial=lambda *a,**k:port)
        import cv2
        import numpy as np
        with tempfile.TemporaryDirectory() as temp, patch.object(ocr,'CAPTURES',Path(temp)), \
             patch.object(ocr,'recognize_text',return_value=('ok','aB 09')), \
             patch('builtins.input',side_effect=['','','q']), contextlib.redirect_stdout(io.StringIO()):
            historical=Path(temp)/'scene.png';historical.write_bytes(b'historical')
            self.assertEqual(ocr.repeat_sessions(args,serial,cv2,np),0)
            self.assertEqual(historical.read_bytes(),b'historical')
            self.assertEqual(len(list(Path(temp).glob('*.rgb565'))),2)
        replies=[p for p in port.writes if p.startswith(b'OCR1|')]
        self.assertEqual(len(replies),2)
        self.assertNotEqual(replies[0].split(b'|')[1],replies[1].split(b'|')[1])
        self.assertEqual(port.clears,2)
        self.assertTrue(port.closed)

    def test_failed_transfer_requires_new_authorization_and_reconnect(self):
        bad,good=ScriptedPort(corrupt=True),ScriptedPort()
        ports=iter([bad,good])
        args=SimpleNamespace(port='MOCK',no_display=True,byte_order='big',output=None,game=False)
        serial=SimpleNamespace(Serial=lambda *a,**k:next(ports))
        import cv2
        import numpy as np
        with tempfile.TemporaryDirectory() as temp, patch.object(ocr,'CAPTURES',Path(temp)), \
             patch.object(ocr,'recognize_text',return_value=('ok','New')) as recognize, \
             patch('builtins.input',side_effect=['','','q']) as authorize, contextlib.redirect_stdout(io.StringIO()):
            ocr.repeat_sessions(args,serial,cv2,np)
            self.assertEqual(recognize.call_count,1)
            self.assertEqual(authorize.call_count,3)
            self.assertEqual(len(list(Path(temp).glob('*.png'))),1)
        self.assertTrue(bad.closed and good.closed)
        self.assertEqual(sum(p.startswith(b'C ') for p in bad.writes),1)
        self.assertEqual(sum(p.startswith(b'C ') for p in good.writes),1)


if __name__=='__main__':
    unittest.main()
