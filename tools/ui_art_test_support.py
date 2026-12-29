"""宿主用 zlib 代替 ROM 解压符号，编译产品图块和回调。/ Build the actual art decoder with host zlib for the ROM calls."""

from pathlib import Path

from builtin_font_host_test import HOST_MINIZ
from pack_ui_art import read_blocks, render

ROOT = Path(__file__).resolve().parents[1]


def art_fixture(work):
    directory = work / "packed_art"
    directory.mkdir(exist_ok=True)
    (directory / "ui_art_data.inc").write_text(render(read_blocks(ROOT / "main/assets")))
    (directory / "esp_attr.h").write_text("#pragma once\n#define EXT_RAM_BSS_ATTR\n")
    (directory / "miniz.h").write_text(HOST_MINIZ.replace("extern atomic_uint", "static atomic_uint"))
    return directory


def art_flags(work):
    return ["-I" + str(art_fixture(work)), str(ROOT / "main/ui/ui_packed_art.c"), "-lz"]
