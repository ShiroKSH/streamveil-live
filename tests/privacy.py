"""End-to-end DirectML OCR on synthetic strings, with no test frames written to disk."""
import argparse
import json
from pathlib import Path
import subprocess

from PIL import Image, ImageDraw, ImageFont
import numpy as np

ROWS = [
    ("Password   preview-only", 1), ("Пароль    не вводите", 1),
    ("Адрес сети    203.0.113.42", 4), ("2001:db8:0:1::42", 4),
    ("mail@example.org", 8), ("+1 (202) 555-0142", 16),
    ("0000 0000 0000 0000", 32), ("Черновик трансляции", 0),
    ("CPU 37%   GPU 40%", 0), ("18:45   LIVE   1080p", 0),
    ("2030-07-14   Обновления", 0), ("API key   preview-only", 2),
    ("Пин-код    0000", 1), ("Номер телефона   +7 000 000 00 00", 16),
    ("Имя пользователя   тест", 64), ("Server   192.0.2.11:8080", 4),
    ("Телевизор 9999 руб.", 0), ("Код подтверждения    000000", 1)
]


def fixture(font, size, light=False):
    base = (244, 245, 248) if light else (16, 20, 26)
    ink = (21, 24, 30) if light else (238, 240, 248)
    frame = Image.new("RGB", (1920, 1080), base)
    draw = ImageDraw.Draw(frame)
    boxes = []
    for col, height in enumerate(size):
        face = ImageFont.truetype(str(font), height)
        for i, (text, category) in enumerate(ROWS):
            point = (54 + col * 550, 36 + i * 55)
            draw.text(point, text, font=face, fill=ink)
            boxes.append((category, draw.textbbox(point, text, font=face)))
    ink_pixels = np.max(np.abs(np.asarray(frame).astype(int) - base), axis=2) > 40
    return frame.resize((1280, 736), Image.Resampling.BILINEAR).convert("RGBA").tobytes(), boxes, ink_pixels


def analyze(process, data, mode):
    process.stdin.write(bytes([mode]) + data)
    process.stdin.flush()
    result = json.loads(process.stdout.readline())
    mask = np.zeros((1080, 1920), bool)
    for x, y, r, b in result["masks"]:
        mask[int(y * 1080):int(b * 1080) + 1, int(x * 1920):int(r * 1920) + 1] = True
    return mask


def score(mask, boxes, pixels, mode):
    observed, expected, mistakes = 0, 0, []
    for idx, (category, (x, y, r, b)) in enumerate(boxes):
        selected = mode == 128 or bool(category & mode)
        ratio = mask[y:b, x:r][pixels[y:b, x:r]].mean()
        if selected:
            expected += 1
            observed += int(ratio >= .99)
        if (selected and ratio < .99) or (not selected and ratio > .01):
            mistakes.append((idx, round(float(ratio), 3)))
    print("mode", mode, "covered", observed, "of", expected, "mismatches", mistakes, flush=True)
    return len(mistakes)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--reader", type=Path, default=Path("build/Release/reader.exe"))
    parser.add_argument("--data", type=Path, default=Path("dist/streamveil/data"))
    parser.add_argument("--font", type=Path, default=Path("C:/Windows/Fonts/segoeui.ttf"))
    parser.add_argument("--small", action="store_true", help="Report smaller font sizes separately")
    args = parser.parse_args()
    errors = 0
    sizes = [12, 14, 16] if args.small else [18, 24, 32]
    with subprocess.Popen([args.reader, args.data], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as reader:
        for light in (False, True):
            data, boxes, pixels = fixture(args.font, sizes, light)
            print("light" if light else "dark", sizes)
            for mode in [127, 123, 126, 128, 0]:
                mask = analyze(reader, data, mode)
                errors += score(mask, boxes, pixels, mode)
        reader.stdin.close()
        if reader.wait() != 0:
            raise OSError("Reader failed")
    if errors and not args.small:
        raise SystemExit("Unexpected OCR masks")


if __name__ == "__main__":
    main()
