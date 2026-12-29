"""Create a synthetic privacy check and verify a matching 1280 by 720 OBS test output."""
from argparse import ArgumentParser
from pathlib import Path
import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFont, PngImagePlugin

ROWS = [
    ('Вход', 'Пароль    только пример'),
    ('Эфир', 'Stream key    preview only'),
    ('Сеть', '203.0.113.42:8080'),
    ('Для писем', 'guest@example.org'),
    ('Для звонков', '+7 (000) 123-45-67'),
    ('Платёж', '0000 1234 0000 0000'),
    ('Профиль', 'Full name    Sample Name'),
]


def build(fonts):
    base, surface, rule = '#15181b', '#1d2125', '#373b40'
    white, gray, lime = '#f6f7fa', '#adb6bd', '#c0f956'
    page = Image.new('RGB', (1280, 720), base)
    draw = ImageDraw.Draw(page)

    def label(x, y, text, size, face='segoeui', color=white, anchor='lm'):
        font = ImageFont.truetype(str(fonts/(face+'.ttf')), size)
        draw.text((x, y), text, font=font, anchor=anchor, fill=color)
        return draw.textbbox((x,y), text, font=font, anchor=anchor)

    label(64, 46, 'StreamVeil', 28, 'segoeuib', lime)
    label(1216, 46, '1280 × 720', 21, 'consola', gray, 'rm')
    draw.line((64, 85, 1216, 85), rule)
    controls = [label(64, 140, 'Проверка перед эфиром', 45, 'segoeuib')]
    label(66, 192, 'При включённой защите должны исчезнуть семь значений и QR-код.', 23, color=gray)
    draw.rounded_rectangle((64, 238, 824, 614), radius=16, fill=surface)
    regions = []
    for i, (name, value) in enumerate(ROWS):
        y = 266 + i*53
        if i:
            draw.line((90, y-26, 798, y-26), rule)
        controls.append(label(90, y, name, 22, color=gray))
        regions.append(label(336, y, value, 25, 'consola'))
    code = cv2.QRCodeEncoder_create().encode('StreamVeil preview')
    unit = 9
    x, y = 914, 260
    size = len(code)*unit
    draw.rounded_rectangle((x-20, y-20, x+size+19, y+size+19), radius=16, fill='#ffffff')
    for row, col in zip(*np.nonzero(code==0), strict=True):
        l, t = int(x+col*unit), int(y+row*unit)
        draw.rectangle((l, t, l+unit-1, t+unit-1), fill=base)
    ink = np.nonzero(code==0)
    regions.append((x+int(ink[1].min())*unit, y+int(ink[0].min())*unit,
                    x+int(ink[1].max()+1)*unit, y+int(ink[0].max()+1)*unit))
    label(x+size//2, 582, 'Тестовый QR-код', 22, 'seguisb', white, 'mm')
    draw.line((64, 653, 1216, 653), rule)
    controls.append(label(64, 684, 'Все данные вымышлены', 21, color=gray))
    controls.append(label(1216, 684, 'REC 00:01:14:23', 22, 'consola', gray, 'rm'))
    return page, regions, controls


def verify(page, regions, controls, capture, skip=None):
    original = np.asarray(page)
    rgba = np.fromfile(capture, np.uint8).reshape((720, 1280, 4))
    if rgba[:, :, 3].min() < 254:
        raise ValueError('Unexpected transparent pixels')
    result = rgba[:, :, :3]
    for i, (l, t, r, b) in enumerate(regions):
        marked = original[t:b, l:r].max(2) > 135
        area = result[t:b, l:r]
        if i+1 == len(regions):
            marked[:] = True
        covered = float(np.mean(area[marked].max(1) < 16))
        if i == skip:
            if not covered <= .01:
                raise ValueError(f'Unexpected mask in region {i+1} of {capture.name}')
        elif not covered >= .99:
            raise ValueError(f'Visible pixels in region {i+1} of {capture.name}')
    for i, (l, t, r, b) in enumerate(controls):
        src = original[t:b, l:r]
        ink = src.max(2) > 110
        if (result[t:b, l:r][ink].max(1) < 20).mean() > .01:
            raise ValueError(f'Unexpected mask on label {i+1} of {capture.name}')
    print(capture.name, 'verified', len(regions), 'regions and', len(controls), 'labels')


if __name__ == '__main__':
    parser = ArgumentParser()
    parser.add_argument('--fonts', type=Path, default=Path('C:/Windows/Fonts'))
    parser.add_argument('--output', type=Path)
    parser.add_argument('--capture', type=Path)
    parser.add_argument('--switches', type=Path, help='OBS --switches output directory')
    args = parser.parse_args()
    page, regions, controls = build(args.fonts)
    if args.output:
        meta = PngImagePlugin.PngInfo()
        meta.add_text('Author', 'ShiroKSH')
        page.save(args.output.with_suffix('.png'), pnginfo=meta)
        args.output.with_suffix('.rgba').write_bytes(page.convert('RGBA').tobytes())
    if args.capture:
        verify(page, regions, controls, args.capture)
    if args.switches:
        for i, field in enumerate(('password', 'keys', 'ip', 'email', 'phone', 'numbers', 'identity', 'qr')):
            verify(page, regions, controls, args.switches / f'no-{field}.rgba', i)
