"""Exercise the actual GPU reader using synthetic values only. Keep the screen in memory."""
from argparse import ArgumentParser
from collections import Counter
import json
from pathlib import Path
import subprocess

from PIL import Image, ImageDraw, ImageFont
import numpy as np

# Every number and address here is a public example, a reserved range or a placeholder.
FIELDS = [
    ('Password', 'preview-only', 1), ('Пароль', 'не вводите', 1),
    ('Код подтверждения', '000000', 1), ('One-time code', '000000', 1),
    ('Пин-код', '0000', 1), ('Verification code', '000000', 1),
    ('API key', 'preview-only', 2), ('Ключ трансляции', 'не вводите', 2),
    ('Stream key', 'example-only', 2), ('Access token', 'preview-only', 2),
    ('', '203.0.113.42', 4), ('', '192.0.2.11:8080', 4),
    ('', '2001:db8:0:1::42', 4), ('', '198.51.100.15', 4),
    ('', 'mail@example.org', 8), ('', 'hello@example.com', 8),
    ('', 'profile@example.net', 8), ('', '+1 (202) 555-0142', 16),
    ('', '+7 000 000 00 00', 16), ('', '202-555-0143', 16),
    ('', '0000 0000 0000 0000', 32), ('Номер карты', '0000 0000', 32),
    ('Card number', '0000 0000', 32), ('', '000000000000', 32),
    ('Имя пользователя', 'тест', 64), ('Home address', 'Demo street', 64),
    ('Фамилия', 'Пример', 64), ('Date of birth', 'DD.MM.YYYY', 64),
    ('', 'CPU 37%   GPU 40%', 0), ('', '18:45   LIVE   1080p', 0),
    ('', 'Осталось 2 минуты', 0), ('', '2030-07-14   Обновления', 0),
    ('', 'Превью трансляции', 0), ('', '14 999 руб.', 0),
    ('', '@channel   спасибо!', 0), ('', 'Chat is online', 0),
    ('', 'Scene 03   Sources', 0), ('', '1920 x 1080   60 FPS', 0),
    ('', '00:13:59 / 07:30:00', 0)
]
OVERLAYS = [
    ('Пароль', 'только пример', 1), ('New password', 'preview only', 1),
    ('Код из СМС', '000000', 1), ('2FA code', '000000', 1),
    ('Backup code', '00000000', 1), ('Login code', '000000', 1),
    ('Ключ потока', 'только пример', 2), ('Токен доступа', 'только пример', 2),
    ('Ключ эфира', 'только пример', 2), ('Primary stream key', 'demo text', 2),
    ('Client secret', 'preview only', 2), ('API token', 'preview only', 2),
    ('', '203.0.113.200:443', 4), ('', '198.51.100.230', 4), ('', '[2001:db8::1]:8080', 4),
    ('', 'demo.user+test@example.com', 8), ('', 'test-42@example.org', 8), ('', 'demo@example.net', 8),
    ('', '+1 202 555 0183', 16), ('', '(202) 555-0161', 16), ('', '+1-202-555-0152', 16),
    ('', '0000 1234 0000 0000', 32), ('', '00000123456789', 32), ('Номер счёта', '0000 0000', 32),
    ('Паспорт', 'только пример', 64), ('Номер документа', '0000 0000', 64),
    ('Фамилия', 'Пример', 64), ('Full name', 'Sample Name', 64),
    ('', 'FPS 144    Ping 35 ms', 0), ('', 'REC 00:01:14:23', 0),
    ('', '2026.01.01    20:05', 0), ('', '16:9 / 1920 x 1080', 0),
    ('', 'Version 9.0.1', 0), ('', 'Профиль автора', 0),
    ('', '12 500 ₽   50%', 0), ('', 'example.com/stream', 0),
    ('', 'Hello @channel. Welcome!', 0), ('', 'Downloads 12.4 MB/s', 0),
    ('', '30/60 FPS    6 000 kbps', 0)
]
FONTS = ['segoeui', 'arial', 'tahoma', 'consola', 'verdana', 'calibri']
HOLDOUT = ['seguisb', 'cour', 'times', 'trebuc', 'georgia', 'bahnschrift']


def render(face, height, light, layout, path, fields=FIELDS):
    base = (242, 245, 248) if light else (20, 23, 31)
    ink = (28, 29, 34) if light else (231, 236, 240)
    page = Image.new('RGB', (1920, 1080), base)
    draw = ImageDraw.Draw(page)
    font = ImageFont.truetype(str(path / (face+'.ttf')), height)
    boxes = []
    for i, (name, value, category) in enumerate(fields):
        x, y = 34 + (i // 13)*630, 21 + i%13 * 81
        if name:
            draw.text((x, y), name, font=font, fill=ink)
            if layout == 'below':
                y += height + 5
            else:
                x += int(np.ceil(font.getlength(name))) + (15 if layout == 'inline' else 92)
        draw.text((x, y), value, font=font, fill=ink)
        x0, y0, x1, y1 = draw.textbbox((x, y), value, font=font)
        assert x1 < 630*((i//13)+1) + 32 and y1 < 1080
        boxes.append((x0, y0, x1, y1))
    # Only pixels of the value itself count. Headings are excluded.
    pixels = np.abs(np.asarray(page)[:, :, 0].astype(np.int16) - base[0]) > 50
    data = page.resize((1280, 736), Image.Resampling.BILINEAR).convert('RGBA').tobytes()
    return data, boxes, pixels


def read(reader, sample, mode):
    data, boxes, pixels = sample
    reader.stdin.write(bytes([mode]) + data)
    reader.stdin.flush()
    reply = json.loads(reader.stdout.readline())
    hidden = np.zeros_like(pixels)
    for left, top, right, bottom in reply['masks']:
        hidden[int(top*1080):int(bottom*1080)+1, int(left*1920):int(right*1920)+1] = True
    rates = []
    for x, y, r, b in boxes:
        rates.append(round(float(hidden[y:b, x:r][pixels[y:b, x:r]].mean()), 6))
    return rates


def repetitions(args):
    fields = [('', str(digit)*n, 32 if n >= 12 else 0)
              for digit in (0, 1, 3, 7, 8, 9) for n in (5, 6, 7, 8, 12, 16)]
    counts = Counter()
    with subprocess.Popen([args.reader, args.data], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as reader:
        for face in FONTS + HOLDOUT:
            for light in (False, True):
                for height in (12, 16, 20, 24, 28):
                    page = render(face, height, light, 'inline', args.fonts, fields)
                    for (_, text, kind), rate in zip(fields, read(reader, page, 32), strict=True):
                        counts[len(text), 'total'] += 1
                        counts[len(text), 'masked'] += rate >= .99 if kind else rate > .01
        reader.stdin.close()
        if reader.wait() != 0:
            raise OSError('Reader failed')
    for n in (5, 6, 7, 8, 12, 16):
        print(n, 'digits', counts[n, 'masked'], 'masked of', counts[n, 'total'])


def main(args):
    if args.repetitions:
        repetitions(args)
        return
    groups = {}
    fields = OVERLAYS if args.overlays else FIELDS
    sizes = ((13, 16), (19, 23)) if args.overlays else ((12, 14, 16), (18, 22, 26))
    with subprocess.Popen([args.reader, args.data], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as reader:
        for face in HOLDOUT if args.holdout else FONTS:
            for light in (False, True):
                for layout in ('inline', 'gap', 'below'):
                    for height in sizes[0]+sizes[1]:
                        ids = face, int(light), layout, height
                        sample = render(face, height, light, layout, args.fonts, fields)
                        groups[','.join(map(str, ids))] = read(reader, sample, 127)
            print(face, len(groups), flush=True)
        reader.stdin.close()
        if reader.wait() != 0:
            raise OSError('Reader failed')
    if args.report:
        args.report.write_text(json.dumps(groups, indent=1), encoding='utf-8')
    for dims, name in zip(sizes, ('small', 'normal'), strict=True):
        counts = Counter()
        for key, rates in groups.items():
            if int(key.split(',')[-1]) not in dims:
                continue
            for i, (field, value, mode) in enumerate(fields):
                counts[mode, 'total'] += 1
                counts[mode, 'masked'] += rates[i] >= .99 if mode else rates[i] > .01
        print(name, [(kind, counts[kind, 'masked'], counts[kind, 'total']) for kind in (1, 2, 4, 8, 16, 32, 64, 0)])


if __name__ == '__main__':
    parser = ArgumentParser()
    parser.add_argument('--reader', type=Path, default=Path('build/Release/reader.exe'))
    parser.add_argument('--data', type=Path, default=Path('dist/streamveil/data'))
    parser.add_argument('--fonts', type=Path, default=Path('C:/Windows/Fonts'))
    parser.add_argument('--report', type=Path)
    parser.add_argument('--holdout', action='store_true')
    parser.add_argument('--overlays', action='store_true')
    parser.add_argument('--repetitions', action='store_true')
    main(parser.parse_args())
