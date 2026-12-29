#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Verify compressed assets against pre-compression hashes and real C render/search paths."""
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import reader_title_style_preview as host

ROOT = Path(__file__).resolve().parents[1]


def values(path, name):
    body = re.search(rf'\b{name}\[[^=]*=\s*\{{(.*?)\}};', path.read_text(), re.S)[1]
    return [int(n, 0) for n in re.findall(r'0x[0-9a-fA-F]+|\d+', body)]


def array(name, kind, data):
    return f'static const {kind} {name}[]={{' + ','.join(map(str, data)) + '};\n'


def fixtures():
    icons = ROOT / 'main/assets/ui_icons.h'
    offsets, data = values(icons, 'ui_icon_offsets'), bytes(values(icons, 'ui_icon_rle'))
    raw = bytearray()
    for start, end in zip(offsets, offsets[1:]):
        for _ in range(72):
            row = bytearray()
            while len(row) < 36:
                assert start < end
                cmd = data[start]; start += 1
                count = (cmd & 127) + 1
                take = 1 if cmd & 128 else count
                assert len(row) + count <= 36 and start + take <= end
                row.extend(data[start:start + take] * (count if cmd & 128 else 1))
                start += take
            raw.extend(row)
        assert start == end
    # Wi-Fi 掩模与固定 SVG 重新同步，单独校验；其余旧图标保留独立基线。
    # Pin the regenerated Wi-Fi mask separately from the otherwise unchanged legacy icons.
    mask_bytes = 72 * 36
    assert len(raw) == 67 * mask_bytes
    assert hashlib.sha256(raw[7 * mask_bytes:8 * mask_bytes]).hexdigest() == '08e7b9df7d2b9c73e712896cb913d579e9f466575962f9d874480172ff4eb709'
    unchanged = raw[:7 * mask_bytes] + raw[8 * mask_bytes:51 * mask_bytes]
    assert hashlib.sha256(unchanged).hexdigest() == '8d11eda5d5a076c0b29161cc2625a08a7c8e4d3b6765b53dfb31fd07f998c658'
    assert hashlib.sha256(raw[51 * mask_bytes:52 * mask_bytes]).hexdigest() == '93506991fc7cd83a12e2bfbdf8492ec04876fa9bebc22a54f40586f4360ca84f'
    assert hashlib.sha256(raw[52 * mask_bytes:53 * mask_bytes]).hexdigest() == 'eec0301d044f83864caffbed723406cc5bb38078655f751465e9667f62b84f3e'
    settings_hashes = (
        'd4870d93244cf61159091e563e1cfd2ed075058dd652cf5fb695901eb971fc4d',  # 弯月 / Moon
        'aafa1458573da41c0f5e6b9440c6241239cd8f37fd733bd50a07104a2f10c671',  # 钥匙孔锁 / Keyhole lock
        'd35cfb607480b21aef52a952d1ab8da1e1854255c07e3ee2eba32483c82b9174',  # 指路牌 / Signpost
    )
    for index, digest in enumerate(settings_hashes, start=53):
        assert hashlib.sha256(raw[index * mask_bytes:(index + 1) * mask_bytes]).hexdigest() == digest
    # 单独固定书架删除图标的 SVG 栅格结果。/ Pin the shelf trash SVG raster independently.
    assert hashlib.sha256(raw[56 * mask_bytes:57 * mask_bytes]).hexdigest() == 'f6f7df315b2dbe28930def9751a1db7a314aec79bc93030bcdc10f263f82959f'
    # 另存十个听书图标的原始像素基线。/ Pin the original pixels of all ten read-aloud icons.
    assert hashlib.sha256(raw[57 * mask_bytes:]).hexdigest() == '7db7e9b563bd026b546a12ae9766f9ba19e992c8b8cdf3df64681ceac12843e1'
    result = array('reference_icons', 'uint8_t', raw)
    digits = ROOT / 'main/assets/calendar_digits.h'
    widths, offsets, data = [values(digits, n) for n in (
        'calendar_digit_widths', 'calendar_digit_offsets', 'calendar_digit_spans')]
    raw, raw_offsets = bytearray(), []
    for d, width in enumerate(widths):
        raw_offsets.append(len(raw)); at, end = offsets[d:d + 2]
        for _ in range(256):
            assert at < end
            count = data[at]; at += 1
            assert at + 2 * count <= end
            row = bytearray((width + 7) // 8); previous = 0
            for _ in range(count):
                start, length = data[at:at + 2]; at += 2
                assert length > 0 and previous <= start < start + length <= width
                for x in range(start, start + length): row[x // 8] |= 1 << (7 - x % 8)
                previous = start + length
            raw.extend(row)
        assert at == end
    assert hashlib.sha256(raw).hexdigest() == '2663b07e912832e6b97d65d49332c8bde2b1db8a136e3c91fd0872142f7b898a'
    result += array('reference_digits', 'uint8_t', raw) + array('reference_digit_offsets', 'uint32_t', raw_offsets)
    table = ROOT / 'components/book_search/search_table.h'
    candidates = table.with_name('search_candidates.h')
    pages, masks, starts, ranks = [values(table, n) for n in (
        'search_pages', 'search_page_masks', 'search_page_starts', 'search_page_ranks')]
    # 独立逐位展开，固定压缩前的顺序和内容。/ Unpack bit by bit against the pre-compression order and values.
    def unpack(path, name, width, count, bias=0):
        data = values(path, name)
        assert len(data) == (width * count + 7) // 8 + 2 and data[-2:] == [0, 0]
        return [bias + sum(((data[i // 8] >> (i % 8)) & 1) << (i - start)
                           for i in range(start, start + width)) for start in range(0, count * width, width)]

    groups = unpack(table, 'search_group_bits', 13, 41923)
    readings = unpack(table, 'search_reading_bits', 9, 10119)
    chars = unpack(candidates, 'ime_character_bits', 15, 27317, 0x4e00)
    offsets = values(candidates, 'ime_character_offsets')
    for seq, expected in (
        (readings, '64d83b3e341906beef747f2616f011ce62f4c56c6366422b533f76a95dd20230'),
        (chars, 'bf96e8d7def6383e9acbfb55553094cdbf436f06950e139f6033789644cd20dc'),
        (offsets, '2cb09b4a510328d02023c96e76602266e0bb7852aca74621590e46d46c34b3ac'),
    ):
        assert hashlib.sha256(struct.pack(f'<{len(seq)}H', *seq)).hexdigest() == expected
    result += array('reference_groups', 'uint16_t', groups)
    result += array('reference_readings', 'uint16_t', readings)
    result += array('reference_candidates', 'uint16_t', chars)
    cps = []
    for i, page in enumerate(pages):
        assert starts[i] == len(cps)
        for word in range(8):
            assert ranks[i * 8 + word] == len(cps) - starts[i]
            cps.extend((page << 8) + word * 32 + bit for bit in range(32) if masks[i * 8 + word] & (1 << bit))
    assert len(cps) == len(groups) == 41923
    digest = hashlib.sha256(b''.join(struct.pack('<IH', cp, group) for cp, group in zip(cps, groups))).hexdigest()
    assert digest == '4d68d1e8c5469edba94111e1b0a79ab867f65aae66319484455468714e8db571'
    return result + array('reference_codepoints', 'uint32_t', cps)


def unit():
    code = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "assets/ui_icons.h"
#include "assets/calendar_digits.h"
#include "book_search.c"
#define UI_GRAY_BLACK 0
#define UI_GRAY_WHITE 255
#define UI_GRAY_LIGHT 0x90
enum EpdRotation {EPD_ROT_LANDSCAPE,EPD_ROT_PORTRAIT,EPD_ROT_INVERTED_LANDSCAPE,EPD_ROT_INVERTED_PORTRAIT};
static enum EpdRotation rotation;
static enum EpdRotation epd_get_rotation(void){return rotation;}
static int epd_width(void){return 192;}
static int epd_height(void){return 160;}
static void epd_draw_pixel(int x,int y,uint8_t value,uint8_t *fb){
    int px=x,py=y;
    if(rotation==EPD_ROT_PORTRAIT){px=191-y;py=x;}
    else if(rotation==EPD_ROT_INVERTED_LANDSCAPE){px=191-x;py=159-y;}
    else if(rotation==EPD_ROT_INVERTED_PORTRAIT){px=y;py=159-x;}
    if(px<0||px>=192||py<0||py>=160)return;
    unsigned index=(py*192+px)/2;
    if(px&1)fb[index]=(fb[index]&0x0f)|(value&0xf0);
    else fb[index]=(fb[index]&0xf0)|(value>>4);
}
static uint8_t epd_get_pixel(int x,int y,int width,int height,const uint8_t *fb){
    if(x<0||x>=width||y<0||y>=height)return 0xff;
    uint8_t b=fb[(y*width+x)/2];return (x&1)?b&0xf0:(b&15)<<4;
}
'''
    kit = ROOT / 'main/ui/ui_kit.c'
    code += host.function('ui_control_gray', ROOT / 'main/ui/ui_kit.h') + '\n'
    for name in ('ui_read_pixel', 'icon_row_decode', 'icon_nibble', 'ui_draw_icon'):
        code += host.function(name, kit) + '\n'
    code += host.function('number', ROOT / 'main/ui/ui_calendar.c') + '\n'
    code += fixtures()
    code += r'''
static int old_nibble(const uint8_t *mask,int x,int y){
    if(x<0)x=0;if(x>71)x=71;if(y<0)y=0;if(y>71)y=71;
    unsigned pixel=y*72+x;uint8_t b=mask[pixel/2];return pixel&1?b&15:b>>4;
}
static void old_icon(uint8_t *fb,int cx,int cy,int size,int icon,uint8_t gray){
    const uint8_t *mask=reference_icons+icon*2592;gray=ui_control_gray(gray);
    int32_t step=(72<<16)/size,half=step/2-(1<<15);
    for(int y=0;y<size;++y)for(int x=0;x<size;++x){
        int32_t sy=y*step+half,sx=x*step+half;int x0=sx>>16,y0=sy>>16,fx=sx&65535,fy=sy&65535;
        int top=(old_nibble(mask,x0,y0)*(65536-fx)+old_nibble(mask,x0+1,y0)*fx)>>16;
        int bottom=(old_nibble(mask,x0,y0+1)*(65536-fx)+old_nibble(mask,x0+1,y0+1)*fx)>>16;
        int cover=(top*(65536-fy)+bottom*fy)>>16;if(!cover)continue;
        int px=cx-size/2+x,py=cy-size/2+y,bg=ui_read_pixel(fb,px,py)<<4;
        epd_draw_pixel(px,py,(bg*(15-cover)+gray*cover+7)/15,fb);
    }
}
static void old_number(uint8_t *fb,int value,int x,int top,int height){
    char digits[4];snprintf(digits,sizeof(digits),"%d",value);
    for(const char *p=digits;*p;++p){
        unsigned d=*p-'0';int sw=calendar_digit_widths[d],stride=(sw+7)/8,width=sw*height/256;
        const uint8_t *bits=reference_digits+reference_digit_offsets[d];
        for(int y=0;y<height;++y)for(int dx=0;dx<width;++dx){
            int sx=dx*sw/width,sy=y*256/height;
            if(bits[sy*stride+sx/8]&(1u<<(7-sx%8)))epd_draw_pixel(x+dx,top+y,0,fb);
        }
        x+=width+8*height/256;
    }
}
static int old_lookup(uint32_t cp){
    size_t lo=0,hi=41923;
    while(lo<hi){size_t mid=lo+(hi-lo)/2;if(reference_codepoints[mid]<cp)lo=mid+1;else hi=mid;}
    return lo<41923&&reference_codepoints[lo]==cp?reference_groups[lo]:-1;
}
static uint8_t actual[192*160/2+32],expected[sizeof(actual)];
static void background(unsigned seed){
    for(unsigned i=0;i<sizeof(actual);++i)actual[i]=(uint8_t)(i*37+seed*113);
    memcpy(expected,actual,sizeof(actual));
}
int main(void){
    const int sizes[]={1,12,24,36,48,72,96,127};
    const uint8_t grays[]={0,0x90,255};
    const int positions[][2]={{80,80},{0,0},{159,191}};
    for(unsigned icon=0;icon<UI_ICON_COUNT;++icon){
        const uint8_t *cursor=ui_icon_rle+ui_icon_offsets[icon],*end=ui_icon_rle+ui_icon_offsets[icon+1];
        for(unsigned row=0;row<72;++row){
            uint8_t decoded[36];const uint8_t *begin=cursor;
            assert(icon_row_decode(&cursor,end,decoded));
            assert(!memcmp(decoded,reference_icons+icon*2592+row*36,36));
            for(const uint8_t *cut=begin;cut<cursor;++cut){const uint8_t *p=begin;assert(!icon_row_decode(&p,cut,decoded));}
        }
        assert(cursor==end);
        for(unsigned s=0;s<sizeof(sizes)/sizeof(*sizes);++s)for(int rot=0;rot<4;++rot)
        for(unsigned pos=0;pos<3;++pos)for(unsigned gray=0;gray<3;++gray){
            rotation=rot;background(gray);
            ui_draw_icon(actual+16,positions[pos][0],positions[pos][1],sizes[s],icon,grays[gray]);
            old_icon(expected+16,positions[pos][0],positions[pos][1],sizes[s],icon,grays[gray]);
            assert(!memcmp(actual,expected,sizeof(actual)));
        }
    }
    uint8_t invalid[]={0xff,0};const uint8_t *p=invalid;uint8_t row[36];assert(!icon_row_decode(&p,invalid+2,row));
    background(1);ui_draw_icon(NULL,0,0,32,0,0);ui_draw_icon(actual+16,0,0,0,0,0);
    ui_draw_icon(actual+16,0,0,32,-1,0);ui_draw_icon(actual+16,0,0,32,UI_ICON_COUNT,0);
    assert(!memcmp(actual,expected,sizeof(actual)));
    const int heights[]={1,32,78,112,184,256,320};
    for(int value=0;value<100;++value)for(unsigned h=0;h<sizeof(heights)/sizeof(*heights);++h)
    for(int rot=0;rot<4;++rot){
        rotation=rot;background(value);
        number(actual+16,value,-17,-11,heights[h]);old_number(expected+16,value,-17,-11,heights[h]);
        assert(!memcmp(actual,expected,sizeof(actual)));
    }
    size_t index=0;
    for(uint32_t cp=0;cp<0x110000;++cp){
        int expected_group=-1;
        if(index<41923&&reference_codepoints[index]==cp)expected_group=reference_groups[index++];
        assert(lookup(cp)==expected_group);
    }
    assert(index==41923&&lookup(UINT32_MAX)==-1);
    for(unsigned i=0;i<10119;++i)
        assert(reading_at(i)==search_syllables+search_syllable_offsets[reference_readings[i]]);
    for(unsigned s=0;s<425;++s){
        size_t begin=ime_character_offsets[s],n=ime_character_offsets[s+1]-begin;
        uint32_t page[17];
        for(size_t skip=0;skip<n;skip+=17){
            size_t got=book_search_candidates(book_search_syllable(s),page,17,skip);
            assert(got==(n-skip>17?17:n-skip));
            for(size_t j=0;j<got;++j)assert(page[j]==reference_candidates[begin+skip+j]);
        }
        assert(book_search_candidates(book_search_syllable(s),page,17,n)==0);
    }
    volatile unsigned sum=0;clock_t start=clock();
    for(unsigned n=0;n<20;++n)for(unsigned i=0;i<41923;++i)sum+=old_lookup(reference_codepoints[i]);
    double old_seconds=(double)(clock()-start)/CLOCKS_PER_SEC;start=clock();
    for(unsigned n=0;n<20;++n)for(unsigned i=0;i<41923;++i)sum+=lookup(reference_codepoints[i]);
    printf("PASS: %u icons across scales/rotations/backgrounds/clipping; 100 numbers; malformed rows; all Unicode mappings; ASan/UBSan\n", (unsigned)UI_ICON_COUNT);
    printf("Host lookup benchmark (not S31): original %.4fs, compact %.4fs, checksum %u\n",old_seconds,(double)(clock()-start)/CLOCKS_PER_SEC,sum);
}
'''
    return code


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(prefix='compact-assets-') as folder:
        path = Path(folder); (path / 'test.c').write_text(unit())
        subprocess.run(['cc', '-std=c11', '-O2', '-g', '-Wall', '-Wextra', '-Werror',
                        '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                        '-I' + str(ROOT / 'main'), '-I' + str(ROOT / 'components/book_search'),
                        '-I' + str(ROOT / 'components/book_search/include'),
                        str(path / 'test.c'), '-o', str(path / 'test')], check=True)
        subprocess.run([str(path / 'test')], check=True)
