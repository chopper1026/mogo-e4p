"""三语开机引导、格式参数和内置字体覆盖。/ First-run setup, format signatures and embedded UI coverage."""
import json
import re
from fontTools.ttLib import TTFont
import subprocess
import tempfile
from pathlib import Path
from ui_art_test_support import art_flags
from locale_test_support import locale_source
from pack_ui_locale import SAME_AS_KEY, pool, render

from gen_ui_hanzi import read_pack

root=Path(__file__).resolve().parents[1]
rows=[json.loads('['+line[1:-2]+']') for line in (root/'main/ui/locale_catalog.inc').read_text().splitlines() if line.startswith('{')]
keys=[r[0] for r in rows]
assert keys==sorted(set(keys))
# 用多字节译文触发分块，核对跨块偏移、块内去重与原文哨兵。
# Force a split with UTF-8 text and check offsets, local deduplication and key sentinels.
long_text='漢'*21844
split_rows=[('A','甲',long_text),('B','甲','B'),('C','丙','cat'),('D','丁','cat')]
assert pool(split_rows,2,4) is None
data,bases,offsets=pool(split_rows,2,2)
assert bases==[0,len(long_text.encode())+1] and offsets==[0,SAME_AS_KEY,0,0]
assert data[bases[1]:]==b'cat\0' and 'CATALOG_STRIDE = 2' in render(split_rows)
assert pool(split_rows,1,2)[2]==[0,0,0,4]
try:
    render([('A','A','x'*SAME_AS_KEY)])
except ValueError:
    pass
else:
    raise AssertionError('Overlong translation would overlap the key sentinel')
formats=re.compile(r'%(?:%|[-+ #0]*\d*(?:\.\d+)?(?:hh|ll|[lhzjtL])?[diuoxXfFeEgGaAcsp])')
# 数字后的百分号可直接接英文单词（如 “20% and”），不是 printf 的空格标志和 %a。
# An English word after a literal percentage (e.g. “20% and”) is not a space-flagged %a conversion.
def signature(text):
    return formats.findall(re.sub(r'(?<=\d)%(?= [A-Za-z]{2,}\b)', '', text))

assert signature('20% and retry: %d') == ['%d']
assert signature('% a / %02d / %%') == ['% a', '%02d', '%%']
# 译文可补零或调整宽度，但实参类型、顺序与长度修饰符必须不变。
# Translations may change padding, but not argument types, order or length modifiers.
def arguments(text):
    return [re.sub(r'^%[-+ #0]*\d*(?:\.\d+)?', '%', spec) for spec in signature(text)]

assert arguments('%02d / %4.2f') == arguments('%d / %f')
assert arguments('%ld') != arguments('%d')
chars=set('简体中文繁體中文English霞鹜新晰黑霞鶩新晰黑')
for key,tw,en in rows:
    assert arguments(key)==arguments(tw)==arguments(en),key
    for value in (key,tw,en):chars.update(value)
# 核对实际随固件交付的 TTF 和补充位图。/ Check the TTF and supplemental bitmaps shipped in the firmware.
with TTFont(root/'main/assets/builtin.ttf') as font:
    covered=set(font.getBestCmap()) | read_pack(root/'main/assets/ui-hanzi.bin').keys()
    missing=sorted(ord(c) for c in chars if c not in '\r\n\t' and ord(c) not in covered)
    assert not missing, missing
with tempfile.TemporaryDirectory(dir=root/'build') as temp:
    t=Path(temp);source=(root/'main/apps/app_setup.c').read_text();(t/'setup_page.inc').write_text(re.sub(r'^#include .*$', '', source, flags=re.M))
    # 测试映像用其只读字符串的最小/最大地址替代 S31 链接符号，查找代码保持原样。
    # Bound the host image's literals in place of S31 linker symbols; retain the real lookup.
    catalog = locale_source().replace('#include "ui_locale.h"', '#undef ui_tr')
    catalog = catalog.replace('extern const char _rodata_start[], _rodata_end[];',
                              'extern uintptr_t _rodata_start, _rodata_end;')
    (t/'catalog.inc').write_text(catalog)
    subprocess.run(['cc','-std=gnu11','-Wall','-Werror','-Wno-unused-function','-Wno-unused-variable','-fsanitize=address,undefined',*['-I'+str(p) for p in [t,root/'tools/transfer_ui_stubs',root/'components/wifi_transfer/include',root/'main/app',root/'main/settings',root/'main/services',root/'main/ui']],str(root/'tools/setup_ui_host_test.c'),*art_flags(t),'-o',str(t/'test')],check=True)
    subprocess.run([str(t/'test')],check=True)
