"""Retrieve the optional training files listed in the pinned manifest."""
from argparse import ArgumentParser
import json
from pathlib import Path
from tools.fetch import fetch, verified


def main():
    parser = ArgumentParser()
    parser.add_argument("corpus", type=Path)
    parser.add_argument("--verify-only", action="store_true")
    args = parser.parse_args()
    base = args.corpus.resolve()
    sources = json.loads(Path(__file__).with_name("sources.json").read_text(encoding="utf-8"))
    for name, (url, sha) in sources.items():
        dest = (base / name).resolve()
        if not dest.is_relative_to(base) or not url.startswith("https://"):
            raise ValueError(f"Invalid source {name}")
        if args.verify_only:
            if not verified(dest, sha):
                raise ValueError(f"Missing file or checksum mismatch for {name}")
        else:
            dest.parent.mkdir(parents=True, exist_ok=True)
            fetch(dest, url, sha)
        print(name, "verified", flush=True)


if __name__ == "__main__":
    main()
