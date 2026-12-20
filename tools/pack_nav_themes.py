#!/usr/bin/env python3
"""将底栏原图按列分割为普通和选中图块。/ Pack idle and selected navigation tiles by column."""
from itertools import groupby
from pathlib import Path
from struct import pack

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]


def encode(tile):
    data = bytearray()
    for y in range(tile.height):
        for gray, run in groupby(tile.crop((0, y, tile.width, y + 1)).tobytes()):
            assert gray % 17 == 0
            length = len(list(run))
            # 高四位存灰阶，低四位为长度，零表示长度另占一字节。
            # High nibble holds gray. Zero in the length nibble introduces an extra byte.
            data.append((gray // 17 << 4) | (length if length < 16 else 0))
            if length >= 16:
                data.append(length)
    return data


def pack_themes():
    # 每组两排，先普通后选中，随后按背景枚举顺序排列图案（跳过无背景）。图标许可见 tools/icons/lucide/LICENSE。
    # Each pair shows idle then selected. Background rows follow enum order, skipping None. See tools/icons/lucide/LICENSE for icon terms.
    sheet = Image.open(ROOT / "tools/icons/nav_themes.png")
    assert sheet.mode == "L" and sheet.size == (684, 832)
    offsets, data = [], bytearray()
    for y in range(0, sheet.height, 104):
        for x in range(0, 684, 171):
            offsets.append(len(data))
            data.extend(encode(sheet.crop((x, y, x + 171, y + 104))))
    assert len(data) <= 65535
    return pack(f"<{len(offsets) + 1}H", *offsets, len(data)) + data


if __name__ == "__main__":
    (ROOT / "main/assets/nav_themes.bin").write_bytes(pack_themes())
