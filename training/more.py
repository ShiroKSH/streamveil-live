"""Retrieve selected inputs for the follow-up experiments. Not part of installation."""
from argparse import ArgumentParser
from concurrent.futures import ThreadPoolExecutor
import csv
import json
from pathlib import Path
import re
import time
from urllib.parse import urlparse

from tools.fetch import fetch, verified, ROOT
from training.clinical import ARCHIVE

WCE = ('https://zenodo.org/api/records/10156571/files/WCEBleedGen%20(updated).zip/content', ARCHIVE)
HOLDOUT = {
    'pets.parquet': (
        'https://huggingface.co/datasets/timm/oxford-iiit-pet/resolve/'
        '089695c834a7deb60505b7cc506672db1c31a6aa/data/test-00000-of-00001.parquet',
        '0997d4744ee6740e96f17f56b40b97c70076a4e4dad565bc63d0ffd03906f754',
    ),
    'art-control.parquet': (
        'https://huggingface.co/datasets/alfredplpl/anime-with-caption-cc0/resolve/'
        '13c9c9a1df5cf927962b575e51b110c4fa113d5c/data/train-00000-of-00042.parquet',
        '56192603057e9d1d990c93bb4686fad0e171ffbed6e55bcb73aa03240ea2f869',
    ),
}


def get(dest, spec, check, interval=0):
    url, digest = spec
    if not verified(dest, digest):
        if check:
            raise ValueError(f'Missing file or mismatched digest for {dest.name}')
        time.sleep(interval)
        fetch(dest, url, digest)


def museum(cache, check):
    folder = cache/'museum'
    folder.mkdir(parents=True, exist_ok=True)
    records = json.loads((ROOT/'training/works.json').read_text(encoding='ascii'))
    hosts = {'nga': 'api.nga.gov', 'cle': 'openaccess-cdn.clevelandart.org'}
    for work in records:
        url, key = work['url'], work['id']
        source = urlparse(url)
        if not re.fullmatch(r'(nga|cle)[0-9]+', key) or source.scheme!='https' or source.netloc!=hosts[key[:3]]:
            raise ValueError('Unexpected public collection record')
        get(folder/(key+'.jpg'), (url, work['sha256']), check, 1.2)
    print(len(records), 'museum works verified')


def open_images(cache, check):
    sources = {'train': {}, 'test': {}, 'validation': {}}
    seen = set()
    with (ROOT/'training/openimages.csv').open(encoding='ascii', newline='') as file:
        for row in csv.DictReader(file):
            split, key, digest = row['split'], row['id'], row['sha256']
            if (split not in sources or key in seen or not re.fullmatch('[a-f0-9]{16}', key)
                    or not re.fullmatch('[a-f0-9]{64}', digest)):
                raise ValueError('Unexpected Open Images record')
            seen.add(key)
            data = {'name': row['name'], 'sha256': digest}
            if split == 'validation':
                data['kind'] = row['kind']
            else:
                data['animal'] = int(row['kind']=='animal')
                data['box'] = [float(row[name]) for name in ('left','top','right','bottom')]
            sources[split][key] = data

    def photo(key):
        url = f'https://open-images-dataset.s3.amazonaws.com/{split}/{key}.jpg'
        get(folder/(key+'.jpg'), (url, records[key]['sha256']), check, .55)

    for split, records in sources.items():
        dev = split == 'validation'
        folder = cache/'ordinary' if dev else cache/'fauna'/split
        folder.mkdir(parents=True, exist_ok=True)
        path = cache/'control.json' if dev else folder.parent/(split+'-verified.json')
        with ThreadPoolExecutor(4) as pool:
            for i, _ in enumerate(pool.map(photo, records), 1):
                if i%500 == 0:
                    print(split, i, 'verified', flush=True)
        if path.exists() or check:
            previous = json.loads(path.read_text(encoding='ascii'))
            if list(previous.items()) != list(records.items()):
                raise ValueError(f'Unexpected metadata in {path.name}')
        else:
            path.write_text(json.dumps(records), encoding='ascii')
        print('Open Images', split, len(records), 'verified', flush=True)


if __name__ == '__main__':
    parser = ArgumentParser()
    parser.add_argument('corpus', type=Path)
    parser.add_argument('cache', type=Path)
    parser.add_argument('--verify-only', action='store_true')
    parser.add_argument('--clinical', action='store_true')
    parser.add_argument('--museum', action='store_true')
    parser.add_argument('--controls', action='store_true')
    parser.add_argument('--open-images', action='store_true')
    args = parser.parse_args()
    args.corpus.mkdir(parents=True, exist_ok=True)
    args.cache.mkdir(parents=True, exist_ok=True)
    if args.clinical:
        get(args.corpus/'blood.zip', WCE, args.verify_only)
        print('WCEbleedGen archive verified')
    if args.museum:
        museum(args.cache, args.verify_only)
    if args.open_images:
        open_images(args.cache, args.verify_only)
    if args.controls:
        for name, spec in HOLDOUT.items():
            get(args.corpus/name, spec, args.verify_only)
            print(name, 'verified')
