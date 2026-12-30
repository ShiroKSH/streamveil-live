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


def suggestions(fonts):
    img = Image.new("RGB", SIZE, "#FFFFFF")
    draw = ImageDraw.Draw(img)
    draw.rectangle((0, 0, SIZE[0], 53), fill="#E5E5E5")
    for i in range(65):
        x = 26+52*i
        draw.ellipse((x-14, 11, x+14, 39), fill="#25292E")
        draw.ellipse((x-8, 17, x+8, 33), fill="#E5E5E5")
        draw.line((x+25, 12, x+25, 41), fill="#B5BABF")
    for i in range(16):
        x = 2150+76*i
        color = ("#20252D", "#F32020", "#059CE8", "#192C40")[i%4]
        draw.regular_polygon((x, 93, 16), 5+i%4, fill=color)
        draw.line((x-7, 94, x+8, 94), fill="#FFFFFF", width=4)
    draw.line((0, 132, SIZE[0], 132), fill="#D6DCE5")
    cases = []
    font = ImageFont.truetype(str(fonts/"segoeui.ttf"), 16)
    for x in (185, 1435, 2700):
        for i, (title, host) in enumerate((
                ("Документация проекта", "192.0.2.11:8080"),
                ("Предпросмотр изменений", "203.0.113.42:1234"),
                ("Local development server", "198.51.100.15:8080"),
                ("Recent projects and revisions", "192.0.2.11:8080"))):
            y = 149+i*55
            draw.text((x, y), title, font=font, fill="#21242B")
            l = x+round(draw.textlength(title, font=font))+10
            draw.text((l, y), host+"/preview", font=font, fill="#006DFF")
            cases.append(draw.textbbox((l, y), host, font=font))
    return img, cases


def score(src, cases, capture, check_titles):
    frame = np.fromfile(capture, dtype=np.uint8).reshape((SIZE[1], SIZE[0], 4))
    dark = frame[:, :, :3].max(axis=2) < 23
    ink = np.asarray(src)[:, :, 2] > 115
    covered = []
    for x, y, r, b in cases:
        covered.append(dark[y:b,x:r][ink[y:b,x:r]].mean() >= .99)
        if check_titles and dark[y:b,x-115:x-20].mean() > .1:
            raise RuntimeError("Address mask covers the preceding title")
    bar_height = 125 if check_titles else 50
    artifacts = int((dark[:bar_height] & (np.asarray(src)[:bar_height].min(2) >= 100)).sum())
    print(capture.name, sum(covered), "of", len(cases), "covered, icon row errors", artifacts)
    return sum(covered), artifacts


if __name__ == "__main__":
    cli = argparse.ArgumentParser()
    cli.add_argument("--fonts", type=Path, default=Path("C:/Windows/Fonts"))
    cli.add_argument("--output", type=Path)
    cli.add_argument("--verify", type=Path)
    cli.add_argument("--suggestions", action="store_true")
    options = cli.parse_args()
    page, regions = (suggestions if options.suggestions else fixture)(options.fonts)
    if options.output:
        options.output.write_bytes(page.convert("RGBA").tobytes())
    if options.verify:
        before, _ = score(page, regions, options.verify/"no-fine.rgba", options.suggestions)
        for effect in ("blur", "mosaic", "solid"):
            after, errors = score(page, regions, options.verify/(effect+".rgba"), options.suggestions)
            minimum = len(regions) if options.suggestions else len(regions)-1
            if errors or after < before or after < minimum:
                raise RuntimeError("Small text or icon regression")
