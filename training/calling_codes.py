"""Build the offline dialling table and enumerate synthetic test cases from a pinned XML file."""
import argparse
from collections import defaultdict
from hashlib import sha256
from pathlib import Path
import re
from xml.etree import ElementTree

SOURCE = "https://raw.githubusercontent.com/google/libphonenumber/v9.0.46/resources/PhoneNumberMetadata.xml"
DIGEST = "b6fc0945c4e1bf7c95e79ff3086c4a853bb5cd52d167283bdd9c5a18b82f82dd"


def plans(path):
    data = path.read_bytes()
    if sha256(data).hexdigest() != DIGEST:
        raise ValueError(f"Expected libphonenumber v9.0.46 from {SOURCE}")
    for region in ElementTree.fromstring(data).findall("./territories/territory"):
        lengths = set()
        for item in region.findall("./*/possibleLengths"):
            for part in item.attrib["national"].split(","):
                bounds = [int(x) for x in re.findall(r"\d+", part)]
                assert 1 <= bounds[0] <= bounds[-1] <= 20
                lengths.update(range(bounds[0], bounds[-1] + 1))
        if not lengths:
            raise ValueError(region.get("id"))
        yield region.get("id"), region.get("countryCode"), sorted(lengths)


def build(metadata):
    lengths = defaultdict(int)
    regions = 0
    for name, prefix, sizes in plans(metadata):
        regions += name != "001"
        for size in sizes:
            lengths[int(prefix)] |= 1 << size
    print(regions, "territories,", len(lengths), "calling codes")
    lines = ["#pragma once", "",
             "// National length bitsets derived from libphonenumber v9.0.46, Apache-2.0.",
             "// Copyright (C) 2009 The Libphonenumber Authors. See NOTICE.md.",
             "// Regenerate with training/calling_codes.py.",
             "static const unsigned int sv_lengths[1000] = {"]
    entries = [f"[{code}] = 0x{bits:x}," for code, bits in sorted(lengths.items())]
    for i in range(0, len(entries), 5):
        lines.append("    " + " ".join(entries[i:i+5]))
    return "\n".join(lines + ["};", ""])


if __name__ == "__main__":
    cli = argparse.ArgumentParser()
    cli.add_argument("metadata", type=Path)
    cli.add_argument("--out", type=Path, default=Path("core/calling_codes.h"))
    cli.add_argument("--check", action="store_true")
    args = cli.parse_args()
    text = build(args.metadata)
    if args.check:
        if args.out.read_text(encoding="ascii") != text:
            raise ValueError("Calling codes are out of date")
    else:
        args.out.write_text(text, encoding="ascii", newline="\n")
