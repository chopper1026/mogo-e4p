#!/usr/bin/env python3
"""构建时无损压缩传书网页。/ Losslessly gzip the transfer page at build time."""

import argparse
import gzip
from io import BytesIO
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--without-tts", action="store_true", help="Omit the local read-aloud setup link")
    args = parser.parse_args()
    page = args.source.read_bytes()
    if args.without_tts:
        start, end = b"<!-- MOGO_TTS -->", b"<!-- /MOGO_TTS -->"
        if page.count(start) != 1 or page.count(end) != 1 or page.index(start) > page.index(end):
            parser.error("Expected one read-aloud navigation block")
        page = page[:page.index(start)] + page[page.index(end) + len(end):]
    buffer = BytesIO()
    # 不写源文件名和构建时间，避免重建产生无意义差异。/ Omit source names and timestamps for reproducible builds.
    with gzip.GzipFile(filename="", fileobj=buffer, mode="wb", compresslevel=9, mtime=0) as output:
        output.write(page)
    packed = buffer.getvalue()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    if not args.output.exists() or args.output.read_bytes() != packed:
        args.output.write_bytes(packed)


if __name__ == "__main__":
    main()
