"""Check each pinned plan and supported length using artificial values. No telephone service."""
import argparse
from collections import Counter
import itertools
from pathlib import Path
import subprocess
import sys

from screencheck import render, read

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from training.calling_codes import plans


def examples(metadata):
    for name, prefix, lengths in plans(metadata):
        for size in lengths:
            digits = ("01234560123456012345")[:size]
            yield name, prefix, size, "+" + prefix + digits
            yield name, prefix, size, "+" + prefix + " " + " ".join(
                digits[i:i+3] for i in range(0, size, 3))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("metadata", type=Path)
    parser.add_argument("--reader", type=Path, default=Path("build/Release/reader.exe"))
    parser.add_argument("--data", type=Path, default=Path("dist/streamveil/data"))
    parser.add_argument("--fonts", type=Path, default=Path("C:/Windows/Fonts"))
    args = parser.parse_args()
    cases = list(examples(args.metadata))
    plans_count = len({(name, prefix) for name, prefix, _, _ in cases})
    assert plans_count == 254
    print(plans_count, "plans", len({x[1] for x in cases}), "calling codes")
    with subprocess.Popen([args.reader, args.data], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as reader:
        for size in (14, 22):
            checks = Counter()
            missing = Counter()
            for light in (False, True):
                for batch in itertools.batched(cases, 39):
                    fields = [("", item[3], 16) for item in batch]
                    image = render("segoeui", size, light, "inline", args.fonts, fields)
                    rates = read(reader, image, 16)
                    for item, rate in zip(batch, rates, strict=True):
                        checks["tested"] += 1
                        if rate >= .99:
                            checks["covered"] += 1
                        else:
                            missing[item[:3]] += 1
            print(size, dict(checks), "misses by plan and length", missing.most_common(8), flush=True)
        reader.stdin.close()
        if reader.wait() != 0:
            raise OSError("Reader failed")


if __name__ == "__main__":
    main()
