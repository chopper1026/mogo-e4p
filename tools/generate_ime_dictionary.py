#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# 从已有官方拼音表生成反向索引；不改变搜索字表。/ Index the existing official table without changing search readings.
import argparse
import re
from pathlib import Path
from generate_search_table import array, pack_values

ROOT = Path(__file__).resolve().parents[1]


def values(source, name):
    match = re.search(rf"\b{name}\[\] = \{{(.*?)\}};", source, re.S)
    return [int(n) for n in re.findall(r"\d+", match[1])]


def unpack(source, name, width, count):
    data = bytes(values(source, name))
    if len(data) != (count * width + 7) // 8 + 2 or data[-2:] != bytes(2):
        raise ValueError(f"Invalid packed table: {name}")
    result = []
    for bit in range(0, count * width, width):
        index, shift = divmod(bit, 8)
        result.append(int.from_bytes(data[index:index + 3], "little") >> shift & ((1 << width) - 1))
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    component = ROOT / "components/book_search"
    source = (component / "search_table.h").read_text()
    pages, masks = values(source, "search_pages"), values(source, "search_page_masks")
    cps = [(page << 8) + low for i, page in enumerate(pages) for low in range(256)
           if masks[i * 8 + low // 32] & (1 << (low % 32))]
    offsets = values(source, "search_group_offsets")
    syllables = values(source, "search_syllable_offsets")
    groups = unpack(source, "search_group_bits", 13, len(cps))
    readings = unpack(source, "search_reading_bits", 9, offsets[-1])
    common = "的一是不了人我在有他这中大来上国个到说们为子和你地出道也时年得就那要下以生会自着去之过家学对可她里后小心多天而能好都然没日于起还发成只如事把无明看本面知现所同手时方女新前想最太见被高用开么将行长身三间加由其从两情进已又些点样意力第话走实定才爱亲当问比很世书水名作每海边信安静远山慢读清晨章客花月风雨空云春夏秋冬你我他她它孩文字篇页故事"
    priority = {ord(ch): i for i, ch in reversed(list(enumerate(common)))}
    # GB2312 一级字排在常用字后，二级字再后；其余基本汉字仍可完整翻页。
    # Rank GB2312 level one/two after common glyphs; retain every other basic Han character.
    level = {}
    for hi in range(0xb0, 0xf8):
        for lo in range(0xa1, 0xff):
            try:
                level[ord(bytes([hi, lo]).decode("gb2312"))] = 0 if hi < 0xd8 else 1
            except UnicodeDecodeError:
                pass
    reverse = [[] for _ in syllables]
    for cp, group in zip(cps, groups):
        if 0x4e00 <= cp <= 0x9fff:
            for index in readings[offsets[group]:offsets[group + 1]]:
                reverse[index].append(cp)
    flat, starts = [], [0]
    for chars in reverse:
        chars.sort(key=lambda cp: (0, priority[cp]) if cp in priority else (1 + level.get(cp, 2), cp))
        flat += chars
        starts.append(len(flat))
    header = """/* SPDX-License-Identifier: MIT
 * 由 tools/generate_ime_dictionary.py 生成，禁止手改。/ Generated; do not edit by hand.
 * 来自 search_table.h 的 pypinyin 0.55.0；许可见 LICENSE.pypinyin。/ Same pinned pypinyin data and license.
 */
"""
    if starts[-1] >= 65536:
        raise ValueError("IME candidate offsets exceed uint16_t")
    packed = pack_values((cp - 0x4e00 for cp in flat), 15)
    header += array("ime_character_offsets", "uint16_t", starts)
    header += array("ime_character_bits", "uint8_t", packed)
    dest = component / "search_candidates.h"
    if args.check:
        if dest.read_text() != header:
            raise ValueError(f"Stale {dest}")
    else:
        dest.write_text(header)
    print(f"IME reverse index: {len(set(flat))} characters, {len(flat)} readings, {len(packed) + len(starts)*2} bytes")


if __name__ == "__main__":
    main()
