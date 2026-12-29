"""Run the DirectML filter on a local clip or PigBench, without retaining video."""
from argparse import ArgumentParser
import json
from pathlib import Path
import subprocess
from zipfile import ZipFile

import cv2
import numpy as np


def images(archive):
    with ZipFile(archive) as source:
        for name in sorted(source.namelist()):
            if not name.startswith("test/images/") or not name.lower().endswith((".jpg", ".jpeg", ".png")):
                continue
            image = cv2.imdecode(np.frombuffer(source.read(name), np.uint8), cv2.IMREAD_COLOR)
            if image is None:
                raise ValueError(f"Cannot decode {name}")
            h, w = image.shape[:2]
            scale = min(1280 / w, 720 / h)
            w, h = round(w * scale), round(h * scale)
            x, y = (1280 - w) // 2, (720 - h) // 2
            frame = np.zeros((720, 1280, 3), np.uint8)
            frame[y:y+h, x:x+w] = cv2.resize(image, (w, h))
            yield frame


def frames(source, count):
    for i in range(count):
        ok, image = source.read()
        if not ok:
            raise OSError(f"Clip ended after {i} frames")
        yield image


def evaluate(args, data, width, height, elapsed):
    proc = [args.probe, args.data, str(width), str(height), str(args.threshold),
            str(int(args.strict)), str(elapsed), str(int(not args.no_scene))]
    scale = min(640 / width, 384 / height)
    w, h = max(1, int(width * scale + .5)), max(1, int(height * scale + .5))
    x, y = (640 - w) // 2, (384 - h) // 2
    rgba = np.full((384, 640, 4), 114, np.uint8)
    total = raw = masked = full = left = right = 0
    times = []
    with subprocess.Popen(proc, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as runner:
        for image in data:
            if image.shape[:2] != (height, width):
                raise ValueError("Frame dimensions changed")
            rgba[y:y+h, x:x+w] = cv2.cvtColor(cv2.resize(image, (w, h)), cv2.COLOR_BGR2RGBA)
            runner.stdin.write(rgba.tobytes())
            runner.stdin.flush()
            line = runner.stdout.readline()
            if not line:
                raise RuntimeError("Probe stopped without a response")
            result = json.loads(line)
            masks = result["masks"]
            total += 1
            raw += any(hit[0] in (2, 6, 7, 9, 11) for hit in result["hits"])
            masked += bool(masks)
            full += [0, 0, 1, 1] in masks
            left += any(box[0] < .5 for box in masks)
            right += any(box[0] >= .5 for box in masks)
            times.append(result["ms"])
        runner.stdin.close()
        if runner.wait() or not total:
            raise RuntimeError("No complete result")
    stats = np.percentile(times[3:] or times, [50, 95]).round(2)
    print(json.dumps(dict(frames=total, candidates=raw, masked=masked, full_frame=full,
                          starts_left=left, starts_right=right, median_ms=stats[0], p95_ms=stats[1])))


def main():
    parser = ArgumentParser()
    parser.add_argument("--probe", type=Path, default=Path("build/Release/probe.exe"))
    parser.add_argument("--data", type=Path, default=Path("dist/streamveil/data"))
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--video", type=Path)
    source.add_argument("--pigbench", type=Path)
    parser.add_argument("--start", type=float, default=0)
    parser.add_argument("--seconds", type=float, default=10)
    parser.add_argument("--threshold", type=float, default=.28)
    parser.add_argument("--strict", action="store_true")
    parser.add_argument("--no-scene", action="store_true")
    args = parser.parse_args()
    if args.start < 0 or args.seconds <= 0 or not .1 <= args.threshold <= .9:
        parser.error("Invalid time range or threshold")
    if args.pigbench:
        evaluate(args, images(args.pigbench), 1280, 720, 250)
        return
    video = cv2.VideoCapture(str(args.video))
    try:
        fps = video.get(cv2.CAP_PROP_FPS)
        if not video.isOpened() or fps <= 0:
            raise OSError("Cannot open clip")
        if args.start and not video.set(cv2.CAP_PROP_POS_FRAMES, round(fps * args.start)):
            raise OSError("Cannot seek to start frame")
        width, height = int(video.get(cv2.CAP_PROP_FRAME_WIDTH)), int(video.get(cv2.CAP_PROP_FRAME_HEIGHT))
        evaluate(args, frames(video, round(fps * args.seconds)), width, height, round(1000 / fps))
    finally:
        video.release()


if __name__ == "__main__":
    main()
