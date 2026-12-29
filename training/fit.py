"""Fit and quantize a small three-way head. The exposure detector stays frozen."""
import argparse
from pathlib import Path
import numpy as np
from sklearn.linear_model import LogisticRegression
from threadpoolctl import threadpool_limits


def save_header(path, quantized, unit):
    with path.open("w", encoding="ascii", newline="\n") as out:
        out.write("#pragma once\n\n")
        out.write("// Quantized context logits in photo, illustration, pig order. Last column is bias.\n")
        out.write(f"static const float sv_unit = {unit:.9e}f;\n")
        out.write("static const short sv_head[3][1001] = {\n")
        for group in quantized:
            out.write("    {\n")
            for start in range(0, len(group), 16):
                out.write("        " + ", ".join(map(str, group[start:start+16])) + ",\n")
            out.write("    },\n")
        out.write("};\n")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("corpus", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()

    def load(stem):
        return np.load(args.corpus / (stem + ".npy"), allow_pickle=False, mmap_mode="r")

    icons = np.concatenate([load(f"icons-{i:02}") for i in range(13)])
    photos, pigs = load("photos"), load("train")
    if len(photos) != 100000 or len(icons) != 100000:
        raise ValueError("Incomplete context corpus")
    photos = np.concatenate([photos, load("photo_windows")])
    pigs = np.concatenate([pigs, load("pig_windows")])
    x = np.concatenate([photos, icons, pigs])
    y = np.repeat(np.arange(3), [len(photos), len(icons), len(pigs)])
    print("Training counts", np.bincount(y), flush=True)
    with threadpool_limits(limits=6):
        model = LogisticRegression(alpha=500, class_weight="balanced", max_iter=500, tol=.00005)
        model.fit(x, y)
    raw = np.column_stack((model.coef_, model.intercept_))
    unit = np.max(np.abs(raw)) / 32760
    q = np.rint(raw / unit).astype(np.int16)
    save_header(args.output, q, unit)
    print("Iterations", model.n_iter_)
    for name in ("val", "test"):
        samples = load(name)
        logits = (samples @ q[:, :-1].T + q[:, -1]) * unit
        margin = logits[:, 2] - logits[:, :2].max(axis=1)
        print(name, "pig margin percentiles", np.percentile(margin, [1, 5, 25, 50, 95]))
        print(name, "margin > 1.2", (margin > 1.2).sum(), "of", len(samples))


if __name__ == "__main__":
    main()
