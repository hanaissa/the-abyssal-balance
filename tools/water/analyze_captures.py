"""Build the water-capture CSVs and SVG plots using Python's standard library."""

import csv
from collections import defaultdict
from html import escape
from itertools import combinations
import json
from pathlib import Path
import re
from statistics import median


ROOT = Path(__file__).resolve().parents[2]
CAPTURES = ROOT / 'captures'
OUTPUT = ROOT / 'docs' / 'water-measurements'
DEPTHS = {'dry': '0%', '50_percent': '50%', '75_percent': '75%', 'full': '100%'}
STAGES = {'50_startup': '50%', '75_hold': '75%', '100_hold': '100%', '50_return_hold': '50%'}
COLORS = ('#156383', '#b44715', '#5f46a3', '#167046', '#9f3662', '#3e5363', '#785211')


def load(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))


def jsonlines(path):
    return [json.loads(line) for line in path.read_text(encoding='utf-8-sig').splitlines() if line.strip()]


def collect():
    runs, inventory = [], []
    for path in sorted(CAPTURES.iterdir()):
        name = path.stem
        if path.suffix not in ('.json', '.jsonl') or not name.startswith(('water-', 'dual-adc-')):
            continue
        if path.suffix == '.jsonl':
            records = jsonlines(path)
            if name.startswith('water-new-'):
                depth = {'half': '50%', '75': '75%', 'full': '100%'}[name.split('-')[2]]
                runs.append((name, depth, 'Replacement, Dec 12', 'direct raw', '',
                             [(r['elapsed_s'], r['raw']) for r in records]))
                inventory.append((path.name, 'Timed trace'))
            else:
                stages = defaultdict(list)
                for row in records:
                    if row['kind'] == 'sample':
                        stages[row['stage']].append((row['stage_s'], row['raw']))
                for stage, rows in stages.items():
                    depth = STAGES.get(stage, 'Transition')
                    runs.append((f'{name}/{stage}', depth, 'Identity unconfirmed',
                                 'logged ADC median', 'Operator stage marker', rows))
                inventory.append((path.name, 'Hold and transition segments analyzed separately'))
            continue

        data = load(path)
        if 'samples_elapsed_s_index_raw' in data:
            runs.append((name, '0%', 'Replacement, Dec 12', 'direct raw', 'Dry inferred from setup',
                         [(t, raw) for t, _, raw in data['samples_elapsed_s_index_raw']]))
        elif name.startswith('dual-adc-'):
            rows = data['readings']
            for field, depth in [('water', 'Unknown'), ('water_discard', 'Unknown'), ('pot', 'Potentiometer')]:
                runs.append((f'{name}/{field}', depth, 'Identity unconfirmed', 'dual ADC',
                             'Depth unspecified', [(r['ms'] / 1000, r[field]) for r in rows]))
        elif 'readings' in data:
            depth = DEPTHS.get(data.get('depth'), 'Unknown')
            sensor = 'Identity unconfirmed'
            mode = 'pre-calibration ADC median'
            notes = []
            if name.startswith(('water-drift-', 'water-power-cycle-', 'water-reseated-',
                                'water-50-percent-', 'water-75-percent-')):
                sensor = 'Original era, Dec 11'
                notes.append('Pre-replacement chronology; event-driven logs')
            if name.startswith(('water-direct-', 'water-replacement-', 'water-lcd-')):
                sensor = 'Replacement era, Dec 11'
            if name.startswith('water-direct-'):
                mode = 'direct raw'
            if name.startswith(('water-pulsed-', 'water-gp28-pulsed-')):
                mode = 'switched raw'
                notes.append('Operator held an unspecified depth')
            if data.get('source_recording') or name.startswith('water-gp28-pulsed-3min'):
                notes.append('Duplicate excerpt or snapshot; exclude from plots and pair comparisons')
            if name.startswith('water-gp28-pulsed-3min'):
                notes.append('Only about 60 seconds recorded despite filename')
            rows = [(r['seconds'] if 'seconds' in r else r['uptime_ms'] / 1000, r['raw'])
                    for r in data['readings']]
            runs.append((name, depth, sensor, mode, '; '.join(notes), rows))
        else:
            detail = 'Metadata or derived summary; no timed trace'
            if 'points' in data:
                detail += '; calibration summaries: ' + json.dumps(data['points'], separators=(',', ':'))
            if 'serial_log' in data:
                raw = list(map(int, re.findall(r'UNCALIBRATED raw=(\d+)', data['serial_log'])))
                if raw:
                    detail += f'; untimed dry log: n={len(raw)}, first={raw[0]}, last={raw[-1]}, '
                    detail += f'min={min(raw)}, median={median(raw)}, max={max(raw)}, span={max(raw)-min(raw)}'
            inventory.append((path.name, detail))
            continue
        inventory.append((path.name, 'Timed trace; see capture statistics'))
    return runs, inventory


def summarize(run):
    name, depth, sensor, mode, notes, rows = run
    values = [value for _, value in rows]
    elapsed = [time - rows[0][0] for time, _ in rows]
    duration = elapsed[-1]
    medians = []
    for start in range(0, (int(duration) + 1) // 10 * 10, 10):
        window = [value for t, value in zip(elapsed, values) if start <= t < start + 10]
        if len(window) >= 10:
            medians.append((start, median(window)))
    tail = medians[-3:]
    recent_tail = (len(tail) == 3 and tail[-1][0] - tail[0][0] == 20
                   and duration - tail[-1][0] < 20)
    stable = (recent_tail
              and max(v for _, v in tail) - min(v for _, v in tail) <= 5)
    settling = ''
    if stable and depth != 'Transition':
        target = median([v for _, v in tail])
        earliest = tail[0][0]
        for start, value in reversed(medians):
            if abs(value - target) > 5 or start < earliest - 10:
                break
            earliest = start
        settling = earliest
    edge = min(10, duration / 2)
    first = median([v for t, v in zip(elapsed, values) if t <= edge])
    last = median([v for t, v in zip(elapsed, values) if t >= duration - edge])
    status = 'transition' if depth == 'Transition' else (
        'tail flat by screen' if stable else ('still varying' if recent_tail else 'insufficient duration or samples'))
    if max(values) >= 4090:
        notes += '; near ADC ceiling; flat output may indicate clipping'
    return [name, depth, sensor, mode, notes.strip('; '), len(values), round(duration, 3),
            values[0], values[-1], min(values), max(values), median(values), max(values)-min(values),
            values[-1]-values[0], first, last, last-first, status, settling]


def write_csv(name, headings, rows):
    with (OUTPUT / name).open('w', newline='', encoding='utf-8') as file:
        writer = csv.writer(file)
        writer.writerow(headings)
        writer.writerows(rows)


def plot(name, title, runs):
    if not runs:
        return
    width, chart_height = 1000, 315
    height = chart_height + 28 * len(runs) + 26
    left, right, top, bottom = 90, 965, 47, 250
    times = [r[5][-1][0]-r[5][0][0] for r in runs]
    xmax = max(times) or 1
    data = [v for r in runs for _, v in r[5]]
    padding = max(2, (max(data) - min(data)) * .04)
    low, high = max(0, min(data)-padding), min(4095, max(data)+padding)
    def x(t): return left + (right-left)*t/xmax
    def y(v): return bottom - (bottom-top)*(v-low)/(high-low)
    svg = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}">',
           '<rect width="100%" height="100%" fill="white"/>',
           '<g font-family="sans-serif" font-size="13" fill="#182735">',
           f'<text x="{left}" y="28" font-size="21" font-weight="bold">{escape(title)}</text>']
    for i in range(6):
        value = low+(high-low)*i/5
        t = xmax*i/5
        svg.extend([f'<path d="M{left} {y(value):.1f}H{right} M{x(t):.1f} {top}V{bottom}" stroke="#dde5eb"/>',
                    f'<text x="{left-9}" y="{y(value)+4:.1f}" text-anchor="end">{value:.0f}</text>',
                    f'<text x="{x(t):.1f}" y="{bottom+20}" text-anchor="middle">{t:.1f}</text>'])
    svg.extend([f'<text x="{(left+right)/2}" y="{bottom+42}" text-anchor="middle">Seconds since first logged sample</text>',
                f'<text transform="translate(23 {(top+bottom)/2}) rotate(-90)" text-anchor="middle">ADC counts</text>'])
    for i, (run_name, _, sensor, mode, _, rows) in enumerate(runs):
        color = COLORS[i % len(COLORS)]
        dash = ' stroke-dasharray="5 3"' if i >= len(COLORS) else ''
        coords = ' '.join(f'{x(t-rows[0][0]):.1f},{y(v):.1f}' for t, v in rows)
        legend_y = chart_height + i*28
        svg.extend([f'<polyline points="{coords}" fill="none" stroke="{color}" stroke-width="1.45"{dash}/>',
                    f'<path d="M{left} {legend_y-4}h28" stroke="{color}" stroke-width="2"{dash}/>',
                    f'<text x="{left+36}" y="{legend_y}">{escape(run_name)} ({escape(sensor)}, {escape(mode)})</text>'])
    svg.append('</g></svg>')
    (OUTPUT / f'{name}.svg').write_text('\n'.join(svg), encoding='utf-8')


def main():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    runs, inventory = collect()
    stats = [summarize(run) for run in runs]
    write_csv('capture-statistics.csv', ['capture', 'depth', 'sensor', 'mode', 'notes', 'samples', 'logged_span_s',
              'initial', 'final', 'minimum', 'maximum', 'median', 'peak_to_peak', 'final_minus_initial',
              'first_up_to_10s_median', 'last_up_to_10s_median', 'median_change', 'tail_screen',
              'approx_settling_s'], stats)
    write_csv('capture-inventory.csv', ['file', 'disposition'], inventory)
    comparisons = []
    eligible = [row for row in stats if row[1] in DEPTHS.values() and 'Duplicate' not in row[4]]
    for a, b in combinations(eligible, 2):
        if a[1] != b[1]:
            low, high = max(a[9], b[9]), min(a[10], b[10])
            comparisons.append([a[0], a[1], b[0], b[1], low if low <= high else '',
                                high if low <= high else '', max(0, high-low+1),
                                'same sensor label and mode' if a[2:4] == b[2:4] else 'mixed or unconfirmed conditions'])
    write_csv('depth-overlaps.csv', ['first_capture', 'first_depth', 'second_capture', 'second_depth',
              'overlap_min', 'overlap_max', 'overlapping_integer_codes', 'comparison_scope'], comparisons)
    for depth, filename in [('0%', 'dry'), ('50%', 'half'), ('75%', 'three-quarters'), ('100%', 'full'),
                            ('Unknown', 'unknown-depth'), ('Transition', 'transitions'), ('Potentiometer', 'potentiometer')]:
        selected = [run for run in runs if run[1] == depth and 'Duplicate' not in run[4]]
        plot(filename, f'{depth if depth != "Unknown" else "Unverified depth"} | water capture analysis', selected)
    print(f'{len(inventory)} capture files indexed, {len(stats)} traces analyzed, {len(comparisons)} depth pairs compared.')


if __name__ == '__main__':
    main()
