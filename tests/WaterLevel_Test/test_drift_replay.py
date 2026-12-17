"""Replay the replacement sensor captures without changing firmware."""

import json
from pathlib import Path
import unittest


CAPTURES = Path(__file__).resolve().parents[2] / 'captures'
BANDS = {0: (22, 46), 500: (1620, 1717), 750: (1684, 2013), 1000: (1843, 2166)}


def classify(raw, previous_display=None):
    """Return the display level and whether the sample can confirm it."""
    matches = [level for level, (low, high) in BANDS.items() if low <= raw <= high]
    if len(matches) == 1:
        return matches[0], True
    if previous_display in matches:
        return previous_display, False
    return None, False


class DriftReplayTest(unittest.TestCase):
    def test_boundaries_and_real_changes(self):
        self.assertEqual(classify(1700), (None, False))
        self.assertEqual(classify(1700, 500), (500, False))
        self.assertEqual(classify(1700, 750), (750, False))
        self.assertEqual(classify(1790, 500), (750, True))
        self.assertEqual(classify(1650, 750), (500, True))
        self.assertEqual(classify(1900, 1000), (1000, False))
        self.assertEqual(classify(2200, 1000), (None, False))

    def test_fixed_depth_captures(self):
        for name, level in [('half', 500), ('75', 750), ('full', 1000)]:
            captures = sorted(CAPTURES.glob(f'water-new-{name}-*.jsonl'))
            self.assertTrue(captures, f'Missing {name} captures')
            for capture in captures:
                with self.subTest(capture=capture.name):
                    raw_values = [json.loads(line)['raw'] for line in capture.read_text().splitlines()]
                    self.assertTrue(raw_values)
                    confirmed = 0
                    for raw in raw_values:
                        displayed, confident = classify(raw, level)
                        self.assertEqual(displayed, level)
                        confirmed += confident
                    print(f'{capture.name}: {confirmed}/{len(raw_values)} confirmed; '
                          'remaining samples held the previous display without confirmation')


if __name__ == '__main__':
    unittest.main()
