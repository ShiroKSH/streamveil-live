"""Generate and score a wide synthetic OBS capture with small numbers and a row of icons."""
import argparse
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

SIZE = (3440, 1440)


def fixture(fonts):
    img = Image.new("RGB", SIZE, "#E4E7EA")
    draw = ImageDraw.Draw(img)
    for i in range(63):
        x = 26 + 54*i
        color = ("#141B25", "#ED1843", "#138CBE", "#2B53C8", "#141B25")[i % 5]
        draw.ellipse((x, 16, x+23, 39), fill=color)
        draw.rectangle((x+9, 21, x+13, 33), fill="#E4E7EA")
        draw.line((x+38, 12, x+38, 44), fill="#B5BABF")
    draw.rectangle((0, 56, SIZE[0], SIZE[1]), fill="#303134")
    font = ImageFont.truetype(str(fonts/"segoeui.ttf"), 12)
    cases = []
    for x in (185, 1570, 2948):
        for i, text in enumerate(("192.0.2.11:8080", "203.0.113.42:1234/page", "00001234   search",
                                  "+7 (000) 123-45-67", "00001234", "198.51.100.15")):
            y = 72+i*40
            ink = "#FFFFFF" if i >= 2 else "#80BFFF"
            draw.text((x, y), text, font=font, fill=ink)
            value = text.split("/")[0].split("   ")[0]
            cases.append(draw.textbbox((x, y), value, font=font))
    return img, cases


def score(src, cases, capture):
    frame = np.fromfile(capture, dtype=np.uint8).reshape((SIZE[1], SIZE[0], 4))
    dark = frame[:, :, :3].max(axis=2) < 23
    ink = np.asarray(src)[:, :, 2] > 115
    covered = []
    for x, y, r, b in cases:
        covered.append(dark[y:b,x:r][ink[y:b,x:r]].mean() >= .99)
    artifacts = int((dark[:50] & (np.asarray(src)[:50].min(2) >= 100)).sum())
    print(capture.name, sum(covered), "of", len(cases), "covered, icon row errors", artifacts)
    return sum(covered), artifacts


if __name__ == "__main__":
    cli = argparse.ArgumentParser()
    cli.add_argument("--fonts", type=Path, default=Path("C:/Windows/Fonts"))
    cli.add_argument("--output", type=Path)
    cli.add_argument("--verify", type=Path)
    options = cli.parse_args()
    page, regions = fixture(options.fonts)
    if options.output:
        options.output.write_bytes(page.convert("RGBA").tobytes())
    if options.verify:
        before, _ = score(page, regions, options.verify/"no-fine.rgba")
        for effect in ("blur", "mosaic", "solid"):
            after, errors = score(page, regions, options.verify/(effect+".rgba"))
            if errors or after < before or after < len(regions)-1:
                raise RuntimeError("Small text or icon regression")
