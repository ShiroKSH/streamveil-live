"""Fold PaddleOCR CTC symbols to a small alphabet. No OCR text is logged."""
from pathlib import Path
import argparse
import unicodedata
import yaml

CYRILLIC = dict(zip("абвгдеёжзийклмнопрстуфхцчшщъыьэюя",
                    "abvgdeejziiklmnoprstufhccss y eua", strict=True))


def symbol(value):
    text = unicodedata.normalize("NFKC", value).lower()
    if text in CYRILLIC:
        text = CYRILLIC[text]
    if text == "×":
        text = "x"
    if text in ("•", "●", "✱", "＊"):
        text = "*"
    return ord(text) if len(text) == 1 and 32 <= ord(text) <= 126 else 32


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("dictionary", type=Path)
    parser.add_argument("header", type=Path)
    args = parser.parse_args()
    tokens = yaml.safe_load(args.dictionary.read_text(encoding="utf-8"))["PostProcess"]["character_dict"]
    values = [0, *map(symbol, tokens), 32]
    if len(values) != 852:
        raise ValueError("Unexpected recognition dictionary")
    with args.header.open("w", encoding="ascii", newline="\n") as out:
        out.write("#pragma once\n\n// Folded PaddleOCR Cyrillic labels, blank first and space last.\n")
        out.write("static const unsigned char sv_characters[852] = {\n")
        for i in range(0, len(values), 24):
            out.write("    " + ", ".join(map(str, values[i:i + 24])) + ",\n")
        out.write("};\n")
