#!/usr/bin/env python3
"""仅压缩已生成的行程编码，不重采样像素。/ Compress existing runs without resampling pixels."""

import argparse
import re
import struct
import zlib
from pathlib import Path


def array(source, name):
    match = re.search(rf"\b{name}\[\]\s*=\s*\{{(.*?)\}};", source, re.S)
    if not match:
        raise ValueError(f"Missing array: {name}")
    return match[1].strip().rstrip(",")


def byte_array(source, name):
    return bytes(int(token, 0) for token in array(source, name).split(","))


def clock_blocks(source):
    data = byte_array(source, "clock_digit_runs")
    entries = array(source, "clock_digits").split("},")
    blocks, cursor = [], 0
    for entry in entries:
        start, size, width, height, _ = map(int, entry.strip().strip("{}").split(","))
        runs = data[start:start + size]
        if (start != cursor or len(runs) != size or width <= 0 or height <= 0 or
                sum((value >> 4) + 1 for value in runs) != width * height):
            raise ValueError("Invalid clock digit runs")
        blocks.append(runs)
        cursor += size
    if cursor != len(data) or len(blocks) != 21:
        raise ValueError("Invalid clock digit index")
    return blocks


def setup_blocks(source):
    def dimension(name):
        return int(re.search(rf"#define SETUP_SAMPLE_{name}\s+(\d+)", source)[1])

    pairs = dimension("WIDTH") * dimension("HEIGHT") // 2
    blocks = []
    for lang in ("CN", "TW", "EN"):
        data = byte_array(source, f"setup_sample_{lang}")
        cursor = total = 0
        while cursor < len(data):
            token = data[cursor]
            count = (token & 127) + 1
            total += count
            cursor += 1 + (count if token & 128 else 0)
        if cursor != len(data) or total != pairs:
            raise ValueError(f"Invalid setup specimen: {lang}")
        blocks.append(data)
    return blocks


def nav_blocks(raw):
    # 前 33 个小端偏移对应 32 个原始图块。/ The first 33 little-endian offsets bound 32 original tiles.
    offsets = struct.unpack_from("<33H", raw)
    data = raw[66:]
    if offsets[0] or offsets[-1] != len(data) or any(a >= b for a, b in zip(offsets, offsets[1:])):
        raise ValueError("Invalid navigation tile index")
    blocks = []
    for start, end in zip(offsets, offsets[1:]):
        pos = start
        for _ in range(104):
            x = 0
            while x < 171:
                if pos >= end:
                    raise ValueError("Truncated navigation tile")
                run = data[pos] & 15
                pos += 1
                if not run and pos < end:
                    run = data[pos]
                    pos += 1
                if not run or x + run > 171:
                    raise ValueError("Invalid navigation run")
                x += run
        if pos != end:
            raise ValueError("Trailing navigation data")
        blocks.append(data[start:end])
    return blocks


def read_blocks(source):
    return {
        "CLOCK": clock_blocks((source / "clock_digits.h").read_text(encoding="utf-8")),
        "SETUP": setup_blocks((source / "setup_font_samples.h").read_text(encoding="utf-8")),
        "NAV": nav_blocks((source / "nav_themes.bin").read_bytes()),
    }


def render(groups):
    payload, indices, ranges = bytearray(), [], []
    maximum = 0
    for kind, blocks in groups.items():
        ranges.append(f"    [UI_ART_{kind}] = {{{len(indices)}, {len(blocks)}}},")
        for raw in blocks:
            packed = zlib.compress(raw, level=9)
            if not raw or len(raw) > 16384 or len(packed) > 65535 or zlib.decompress(packed) != raw:
                raise ValueError(f"Invalid or oversized {kind} art block")
            indices.append(f"    {{{len(payload)}, {len(packed)}, {len(raw)}}},")
            payload.extend(packed)
            maximum = max(maximum, len(raw))
    lines = ["// 构建生成的无损图块。/ Generated lossless art blocks.",
             f"enum {{ ART_BUFFER_SIZE = {maximum} }};",
             "static const art_range_t art_ranges[] = {", *ranges, "};",
             "static const art_block_t art_blocks[] = {", *indices, "};",
             "static const uint8_t art_payload[] = {"]
    lines.extend("    " + ",".join(map(str, payload[i:i + 24])) + "," for i in range(0, len(payload), 24))
    return "\n".join(lines + ["};", ""])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    data = render(read_blocks(args.source)).encode("utf-8")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    if not args.output.exists() or args.output.read_bytes() != data:
        args.output.write_bytes(data)


if __name__ == "__main__":
    main()
