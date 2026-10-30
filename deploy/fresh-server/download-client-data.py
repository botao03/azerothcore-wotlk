#!/usr/bin/env python3
"""Download pinned official client data and extract it into an empty data directory."""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import urllib.request
import zipfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--server-root', required=True, type=Path)
    parser.add_argument('--archive', type=Path, help='Use an already downloaded official Data.zip')
    parser.add_argument('--download-only', action='store_true')
    args = parser.parse_args()
    metadata = json.loads((Path(__file__).with_name('client-data.json')).read_text(encoding='utf-8'))
    root = args.server_root.resolve()
    archive = args.archive.resolve() if args.archive else root / 'downloads' / 'Data-v20.0.zip'
    if not archive.is_file():
        if args.archive:
            parser.error('Specified archive does not exist.')
        archive.parent.mkdir(parents=True, exist_ok=True)
        temporary = archive.with_suffix('.download')
        print('Downloading the official v20.0 enUS data archive (about 1.2 GB).', flush=True)
        with urllib.request.urlopen(metadata['url'], timeout=60) as response:
            with temporary.open('wb') as output:
                shutil.copyfileobj(response, output, 1024 * 1024)
        temporary.replace(archive)
    digest = hashlib.sha256()
    with archive.open('rb') as stream:
        while block := stream.read(1024 * 1024):
            digest.update(block)
    if archive.stat().st_size != metadata['bytes'] or digest.hexdigest() != metadata['sha256']:
        raise SystemExit('Official data checksum does not match. Archive was not extracted.')
    print('Official data checksum verified.')
    if args.download_only:
        return
    destination = root / 'data'
    if destination.exists() and any(destination.iterdir()):
        raise SystemExit('Data directory is not empty. Refusing to replace existing files.')
    with zipfile.ZipFile(archive) as package:
        for member in package.infolist():
            target = (destination / member.filename).resolve()
            if not target.is_relative_to(destination.resolve()):
                raise SystemExit('Unsafe path in data archive.')
            if (member.external_attr >> 16) & 0o170000 == 0o120000:
                raise SystemExit('Symbolic links are not accepted in the archive.')
        destination.mkdir(parents=True, exist_ok=True)
        package.extractall(destination)
    print('Official data extracted to ' + str(destination))


if __name__ == '__main__':
    main()
