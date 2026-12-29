#!/usr/bin/env python3
"""将界面译文存为可直接取址的 UTF-8 字符串池。/ Pack UI translations into directly addressable UTF-8 pools."""

import argparse
import json
from pathlib import Path

SAME_AS_KEY = 0xffff


def read_rows(source):
    rows = []
    for number, line in enumerate(source.read_text(encoding="utf-8").splitlines(), 1):
        line = line.strip()
        if not line or line.startswith("//"):
            continue
        if not line.startswith("{") or not line.endswith("},"):
            raise ValueError(f"Unexpected catalog syntax at line {number}")
        row = json.loads("[" + line[1:-2] + "]")
        if len(row) != 3 or any(not isinstance(s, str) or "\0" in s for s in row):
            raise ValueError(f"Invalid catalog row at line {number}")
        if rows and rows[-1][0] >= row[0]:
            raise ValueError(f"Duplicate or unsorted key at line {number}")
        rows.append(row)
    if not rows:
        raise ValueError("Empty UI catalog")
    return rows


def pool(rows, lang, stride):
    data, bases, offsets = bytearray(), [], []
    for start in range(0, len(rows), stride):
        bases.append(len(data))
        seen = {}
        for row in rows[start:start + stride]:
            text = row[lang]
            if text == row[0]:
                offsets.append(SAME_AS_KEY)
                continue
            if text not in seen:
                seen[text] = len(data) - bases[-1]
                data.extend(text.encode("utf-8") + b"\0")
                if len(data) - bases[-1] > SAME_AS_KEY:
                    return None
            offsets.append(seen[text])
    return data, bases, offsets


def render(rows):
    # 单池溢出时按二次幂分块。每块偏移仍为 16 位，0xffff 表示原文。
    # Split on power-of-two row boundaries when needed. Reserve offset 0xffff for the key.
    stride = 1 << (len(rows) - 1).bit_length()
    while stride:
        tw, en = (pool(rows, lang, stride) for lang in (1, 2))
        if tw is not None and en is not None:
            break
        stride //= 2
    if not stride:
        raise ValueError("A single translation exceeds the 16-bit pool capacity")
    lines = ["// 自动生成，请修改 locale_catalog.inc。/ Generated from locale_catalog.inc.",
             f"enum {{ CATALOG_STRIDE = {stride} }};", "static const entry_t catalog[] = {"]
    for row, a, b in zip(rows, tw[2], en[2]):
        lines.append(f"    {{{json.dumps(row[0], ensure_ascii=False)}, {a}, {b}}},")
    lines.append("};")
    for name, (data, bases, _) in (("tw", tw), ("en", en)):
        lines.append(f"static const uint32_t {name}_bases[] = {{" + ", ".join(map(str, bases)) + "};")
        lines.append(f"static const uint8_t {name}_pool[] = {{")
        data = data or bytes(1)
        lines.extend("    " + ",".join(map(str, data[i:i+24])) + "," for i in range(0, len(data), 24))
        lines.append("};")
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    data = render(read_rows(args.source)).encode("utf-8")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    if not args.output.exists() or args.output.read_bytes() != data:
        args.output.write_bytes(data)


if __name__ == "__main__":
    main()
