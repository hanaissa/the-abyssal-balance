"""Capture ADCDrift_Test's 360 paired, unfiltered ADC measurements."""
import argparse
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import statistics
import time

import serial


def summarize(rows, key):
    values = [row[key] for row in rows]
    if not values:
        return {'samples': 0}
    first = [r[key] for r in rows if r['ms'] < 30000]
    last = [r[key] for r in rows if r['ms'] >= 150000]
    times = [r['ms'] / 60000 for r in rows]
    center_t, center_y = statistics.mean(times), statistics.mean(values)
    denominator = sum((t - center_t) ** 2 for t in times)
    slope = sum((t - center_t) * (y - center_y) for t, y in zip(times, values)) / denominator if denominator else None
    return {'samples': len(values), 'minimum': min(values), 'maximum': max(values),
            'mean': statistics.mean(values), 'first_30s_mean': statistics.mean(first) if first else None,
            'last_30s_mean': statistics.mean(last) if last else None,
            'mean_change': statistics.mean(last) - statistics.mean(first) if first and last else None,
            'slope_counts_per_minute': slope,
            'saturated_samples': sum(v in (0, 4095) for v in values)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', default='COM3')
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    if args.output.exists():
        raise SystemExit('Refusing to overwrite existing recording')
    rows, messages = [], []
    pattern = re.compile(r'PAIR sample=(\d+) ms=(\d+) pot=(\d+) water=(\d+) pot_discard=(\d+) water_discard=(\d+) dt_us=(\d+)')
    status = 'incomplete'
    args.output.parent.mkdir(parents=True, exist_ok=True)

    def save():
        data = {'recorded_at_utc': datetime.now(timezone.utc).isoformat(), 'status': status,
                'pot_gpio': 26, 'water_gpio': 28, 'discard_first_after_switch': True,
                'interval_ms': 500, 'requested_duration_s': 180,
                'readings': rows, 'messages': messages,
                'summary': {key: summarize(rows, key) for key in ('pot', 'water')}}
        args.output.write_text(json.dumps(data, indent=2) + '\n')

    try:
        with serial.Serial(args.port, 115200, timeout=0.2) as port:
            deadline = time.monotonic() + 10
            while time.monotonic() < deadline:
                line = port.readline().decode(errors='replace').strip()
                if line:
                    messages.append(line)
                    print(line, flush=True)
                if line.startswith('READY dual ADC:'):
                    break
            else:
                raise RuntimeError('Expected dual ADC firmware READY message; not starting')
            port.write(b's')
            port.flush()
            deadline = time.monotonic() + 195
            next_report = 60
            while time.monotonic() < deadline:
                line = port.readline().decode(errors='replace').strip()
                match = pattern.fullmatch(line)
                if match:
                    row = dict(zip(('sample', 'ms', 'pot', 'water', 'pot_discard', 'water_discard', 'dt_us'), map(int, match.groups())))
                    if row['sample'] != len(rows) + 1:
                        raise RuntimeError('Sample sequence discontinuity; possible restart or lost data')
                    if any(not 0 <= row[key] <= 4095 for key in ('pot', 'water', 'pot_discard', 'water_discard')):
                        raise RuntimeError('Invalid ADC value')
                    rows.append(row)
                    if len(rows) >= next_report:
                        window = rows[-60:]
                        print(json.dumps({'elapsed_s': (row['ms'] + 500) / 1000,
                                          'pot_range': [min(r['pot'] for r in window), max(r['pot'] for r in window)],
                                          'water_range': [min(r['water'] for r in window), max(r['water'] for r in window)],
                                          'pot_mean': round(statistics.mean(r['pot'] for r in window), 2),
                                          'water_mean': round(statistics.mean(r['water'] for r in window), 2)}), flush=True)
                        save()
                        next_report += 60
                elif line:
                    messages.append(line)
                    print(line, flush=True)
                    if line.startswith('END '):
                        if len(rows) != 360:
                            raise RuntimeError('Expected exactly 360 paired samples')
                        status = 'complete'
                        break
            else:
                raise RuntimeError('Timed out before END marker')
    except Exception as error:
        messages.append(str(error))
        status = 'error'
        raise
    finally:
        save()
        print('SAVED ' + str(args.output), flush=True)
        print(json.dumps({key: summarize(rows, key) for key in ('pot', 'water')}), flush=True)


if __name__ == '__main__':
    main()
