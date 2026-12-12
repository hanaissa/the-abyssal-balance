"""Record uninterrupted Pico telemetry with externally marked depth changes.

The control JSON has {"stage": "50_startup"}; change stage without closing
serial or restarting the Pico. Set {"stage": "finished", "stop": true} to end.
Raw telemetry is the production five-sample median, before calibration.
"""
import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import statistics
import time

import serial


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', default='COM3')
    parser.add_argument('--control', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--seconds', type=float, default=1800)
    args = parser.parse_args()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    started = time.monotonic()
    previous_stage = None
    previous_uptime = None
    window = []
    report_at = 30
    stage_at = started
    pattern = re.compile(r'WATER ms=(\d+) raw=(\d+) current=(\d+)')
    with args.output.open('x', encoding='utf-8') as log:
        def emit(record):
            record['elapsed_s'] = round(time.monotonic() - started, 3)
            record['utc'] = datetime.now(timezone.utc).isoformat()
            log.write(json.dumps(record) + '\n')
            log.flush()

        with serial.Serial(args.port, 115200, timeout=0.2) as port:
            print(f'Logging {args.port} to {args.output}', flush=True)
            emit({'kind': 'start', 'port': args.port})
            while time.monotonic() - started < args.seconds:
                control = json.loads(args.control.read_text(encoding='utf-8-sig'))
                stage = control['stage']
                if stage != previous_stage:
                    emit({'kind': 'stage', 'stage': stage})
                    print(f'STAGE {stage}', flush=True)
                    previous_stage = stage
                    stage_at = time.monotonic()
                    window = []
                    report_at = time.monotonic() - started + 30
                if control.get('stop'):
                    break
                try:
                    line = port.readline().decode(errors='replace').strip()
                except serial.SerialException as error:
                    emit({'kind': 'serial_error', 'error': str(error)})
                    raise
                if line:
                    match = pattern.fullmatch(line)
                    if match:
                        uptime, raw, current = map(int, match.groups())
                        if previous_uptime is not None and uptime < previous_uptime:
                            emit({'kind': 'restart_detected', 'previous_ms': previous_uptime,
                                  'uptime_ms': uptime})
                            print('WARNING: Pico uptime reset', flush=True)
                        previous_uptime = uptime
                        emit({'kind': 'sample', 'stage': stage,
                              'stage_s': round(time.monotonic() - stage_at, 3),
                              'uptime_ms': uptime, 'raw': raw, 'current': current})
                        window.append(raw)
                    else:
                        emit({'kind': 'message', 'stage': stage, 'text': line})
                        if 'FAIL:' in line:
                            print(line, flush=True)
                if time.monotonic() - started >= report_at:
                    summary = {'kind': 'window', 'stage': stage, 'samples': len(window),
                               'stage_s': round(time.monotonic() - stage_at, 1)}
                    if window:
                        summary.update(minimum=min(window), maximum=max(window),
                                       mean=round(statistics.mean(window), 2),
                                       first=window[0], last=window[-1])
                    emit(summary)
                    print(json.dumps(summary), flush=True)
                    window = []
                    report_at += 30
            emit({'kind': 'end', 'stage': previous_stage})


if __name__ == '__main__':
    main()
