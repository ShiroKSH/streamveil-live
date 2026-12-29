"""Distinguish drawn characters from photos using frozen ImageNet features."""
import argparse
from pathlib import Path
import numpy as np
from sklearn.linear_model import SGDClassifier
from threadpoolctl import threadpool_limits


def save(path, net):
    coef = np.concatenate([net.coef_[0], net.intercept_])
    scale = np.max(np.abs(coef)) / 32760
    q = np.rint(coef / scale).astype(np.int16)
    with path.open("w", encoding="ascii", newline="\n") as out:
        out.write("#pragma once\n\n")
        out.write("// Quantized photo vs illustrated character classifier, bias last.\n")
        out.write(f"static const float sv_character_unit = {scale:.9e}f;\n")
        out.write("static const short sv_character[1001] = {\n")
        for i in range(0, len(q), 16):
            out.write("    " + ", ".join(map(str, q[i:i + 16])) + ",\n")
        out.write("};\n")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("corpus", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()

    def load(stem):
        return np.load(args.corpus / (stem + ".npy"), mmap_mode="r", allow_pickle=False)

    photos = load("photos")
    drawings = np.concatenate([load(f"figures-{i:02}") for i in range(10)])
    if photos.shape != (100000, 1000) or drawings.shape != photos.shape:
        raise ValueError("Expected two complete sets of features")
    other = np.concatenate([load("photo_windows"), load("pig_windows"), load("train")])

    def fit(count):
        x = np.concatenate([photos[:count], other, drawings[:count]])
        y = np.repeat([0, 1], [count + len(other), count])
        print("Training counts", np.bincount(y), flush=True)
        return SGDClassifier(loss="log_loss", alpha=.015, max_iter=24, tol=None,
                             random_state=47, average=True, class_weight="balanced").fit(x, y)

    with threadpool_limits(limits=4):
        probe = fit(90000)
        print("Correct before refit on last 10000 of each set",
              (probe.predict(photos[90000:]) == 0).sum(), (probe.predict(drawings[90000:]) == 1).sum())
        save(args.output, fit(100000))


if __name__ == "__main__":
    main()
