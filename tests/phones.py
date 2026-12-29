"""Check phone-only masks on synthetic numbers with different dialling conventions."""
import argparse
from collections import Counter
import json
from pathlib import Path
import subprocess

from screencheck import FONTS, HOLDOUT, read, render

# All the examples are invented strings for local rendering. No dialling or lookup.
EXAMPLES = {
    'ru': [
        '+7 (000) 123-45-67', '8 (000) 123-45-67', '8 000 123 45 67',
        '80001234567', '+70001234567', '0001234567', '(000) 123-45-67',
        '7-000-123-45-67', '+7 000 000 00 00', '+7.000.123.45.67',
        '+7(000)1234567', '+7  000  123  45  67', '8-000-123-45-67',
    ],
    'intl': [
        '+1 (202) 555-0142', '+44 0000 123 456', '+49 (0) 000 123456',
        '+33 0 00 12 34 56', '+91-00000-12345', '+81 00 1234 5678',
        '+358 00 123 4567', '+380 (00) 123-45-67', '+971 00 123 4567',
        '00 44 0000 123 456', '+599 000 1234', '+0001234', '+000 123 456 789 012',
        '+49 (0) 00/0001234',
    ],
    'local': ['123-45-67', '123 45 67', '555-0142', '0000 1234', '000-123-456',
              '5550142', '00001234', '000123456'],
    'neutral': [
        'REC 00:01:14:23', '1920 x 1080   60 FPS', '1920 × 1080',
        '14.07.2030', '2030-07-14', '2026.01.01    20:05', '00:13:59 / 07:30:00',
        'CPU 37%   GPU 40%', '12 500 руб.', '+100 XP', '203.0.113.42:8080',
        '0000 1234 0000 0000', 'v1.12.3', '14-07-2030', '1 234 567 ₽',
        '16:9 / 1920 x 1080', '30/60 FPS    6 000 kbps', '1.2.3.4', '60 + 144 FPS',
    ]
}


def displays(fonts, holdout):
    for font in HOLDOUT if holdout else FONTS:
        for light in (False, True):
            for size in (12, 14, 16, 18, 22, 26):
                for group, values in EXAMPLES.items():
                    sample = render(font, size, light, 'inline', fonts, [('', v, 16) for v in values])
                    yield (group, font, int(light), size), sample


def summary(results):
    for name in ('small', 'normal'):
        scores = Counter()
        for key, rates in results.items():
            group, _, _, size = key.split(',')
            if (int(size) < 18) != (name == 'small'):
                continue
            scores[group, 'total'] += len(rates)
            scores[group, 'hidden'] += sum(r > .01 if group == 'neutral' else r >= .99 for r in rates)
        print(name, [(g, scores[g, 'hidden'], scores[g, 'total']) for g in EXAMPLES])


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--reader', type=Path, default=Path('build/Release/reader.exe'))
    parser.add_argument('--data', type=Path, default=Path('dist/streamveil/data'))
    parser.add_argument('--fonts', type=Path, default=Path('C:/Windows/Fonts'))
    parser.add_argument('--holdout', action='store_true')
    parser.add_argument('--report', type=Path)
    args = parser.parse_args()
    with subprocess.Popen([args.reader, args.data], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as reader:
        results = {','.join(map(str, key)): read(reader, sample, 16)
                   for key, sample in displays(args.fonts, args.holdout)}
        reader.stdin.close()
        if reader.wait() != 0:
            raise OSError('Reader failed')
    if args.report:
        args.report.write_text(json.dumps(results), encoding='utf-8')
    summary(results)
