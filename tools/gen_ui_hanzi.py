#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# 中文：把内建黑体缺少的 GB2312 与本地化汉字生成分块压缩位图，避免整份字体驻留。
# English: Generate block-compressed missing GB2312 and localized Han glyphs from the built-in face without retaining a whole font in RAM.
import argparse, ctypes, hashlib, json, os, shlex, struct, subprocess, zlib
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
BASE=24
BLOCK=32
RECORD=77

def read_pack(path):
    data=path.read_bytes()
    magic,count,base,block=struct.unpack_from('<4sIII',data)
    if (magic,base,block)!=(b'PIF1',BASE,BLOCK) or not 0<count<=6763:
        raise ValueError(f'invalid UI Han header: {path}')
    chars=struct.unpack_from(f'<{count}H',data,16)
    blocks=(count+BLOCK-1)//BLOCK
    offsets=struct.unpack_from(f'<{blocks+1}I',data,16+2*count)
    payload=memoryview(data)[16+2*count+4*(blocks+1):]
    if (tuple(sorted(set(chars)))!=chars or offsets[0]!=0 or offsets[-1]!=len(payload)
            or any(a>=b for a,b in zip(offsets,offsets[1:]))):
        raise ValueError(f'invalid UI Han index: {path}')
    records={}
    for index,(start,end) in enumerate(zip(offsets,offsets[1:])):
        chunk=zlib.decompress(payload[start:end])
        group=chars[index*BLOCK:(index+1)*BLOCK]
        if len(chunk)!=len(group)*RECORD:
            raise ValueError(f'invalid UI Han block {index}: {path}')
        records.update((cp,chunk[i*RECORD:(i+1)*RECORD]) for i,cp in enumerate(group))
    return records


def main():
    from fontTools import subset
    from fontTools.ttLib import TTFont
    from fontTools.varLib.instancer import instantiateVariableFont
    parser=argparse.ArgumentParser()
    parser.add_argument('--src',type=Path,default=ROOT/'sdcard/fonts/Hei.ttf')
    parser.add_argument('--extend-existing',action='store_true',
                        help='add missing localized glyphs without rerasterizing the shipped records')
    args=parser.parse_args()
    out=ROOT/'main/assets/ui-hanzi.bin'
    wanted=set()
    for line in (ROOT/'main/ui/locale_catalog.inc').read_text().splitlines():
        if line.startswith('{'):
            for value in json.loads('['+line[1:-2]+']'):
                wanted.update(ord(c) for c in value if c not in '\r\n\t')
    with TTFont(ROOT/'main/assets/builtin.ttf') as builtin:
        covered=set(builtin.getBestCmap())
    records=read_pack(out) if args.extend_existing else {}
    legacy=set()
    if not args.extend_existing:
        for hi in range(0xb0,0xf8):
            for lo in range(0xa1,0xff):
                try:wanted.add(ord(bytes([hi,lo]).decode('gb2312')))
                except UnicodeDecodeError:pass
        # 黄历词条「安碓磑」含GB2312以外的字。/ The almanac mill-installation term needs a non-GB2312 glyph.
        wanted.add(ord("磑"))
        # 保留补充库已有的重复字形。/ Retain legacy duplicate glyph coverage.
        legacy=set(map(ord,"省考庄眉锋抗尘锯冰阴暴冻霾浓雪扬晴雷雹齿"))
    chars=sorted(((wanted-covered)|legacy)-records.keys())
    if not chars:
        return
    if chars[-1] > 0xffff or len(chars)+len(records)>6763:
        raise ValueError('UI Han pack exceeds the firmware index limits')
    work=ROOT/'build/ui-hanzi-generator';work.mkdir(parents=True,exist_ok=True)
    dest=work/'medium.ttf';stamp=work/'source.sha256'
    digest=hashlib.sha256(args.src.read_bytes())
    if args.extend_existing:
        digest.update(struct.pack(f'<{len(chars)}H',*chars))
    digest=digest.hexdigest()
    if not dest.is_file() or not stamp.is_file() or stamp.read_text()!=digest:
        with TTFont(args.src) as font:
            if args.extend_existing:
                selected=subset.Subsetter();selected.populate(unicodes=chars);selected.subset(font)
            instantiateVariableFont(font,{'wght':500},inplace=True)
            font.save(dest)
        stamp.write_text(digest)
    helper=work/'glyph.c';helper.write_text('''#include <stdint.h>
#include <string.h>
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
static stbtt_fontinfo font;
int init(const unsigned char *data){return stbtt_InitFont(&font,data,stbtt_GetFontOffsetForIndex(data,0));}
int render(uint32_t cp,uint8_t *out){
 if(!stbtt_FindGlyphIndex(&font,cp))return 0;
 float s=stbtt_ScaleForPixelHeight(&font,24);int x0,y0,x1,y1,advance,left;
 stbtt_GetCodepointBitmapBox(&font,cp,s,s,&x0,&y0,&x1,&y1);
 stbtt_GetCodepointHMetrics(&font,cp,&advance,&left);
 int w=x1-x0,h=y1-y0;if(w<1||h<1||w>24||h>24)return 0;
 uint8_t pixels[576]={0};stbtt_MakeCodepointBitmap(&font,pixels,w,h,w,s,s,cp);
 memset(out,0,77);out[0]=(uint8_t)x0;out[1]=(uint8_t)y0;out[2]=w;out[3]=h;out[4]=(int)(advance*s+0.5f);
 for(int y=0;y<h;y++)for(int x=0;x<w;x++)if(pixels[y*w+x]>=96)out[5+(y*24+x)/8]|=1u<<((y*24+x)%8);
 return 1;
}
''')
    libpath=work/'glyph.dylib';subprocess.run([*shlex.split(os.environ.get('CC','cc')),'-shared','-fPIC','-O2','-I'+str(ROOT/'main/font'),str(helper),'-o',str(libpath)],check=True)
    lib=ctypes.CDLL(str(libpath));buffer=ctypes.create_string_buffer(dest.read_bytes());assert lib.init(buffer)
    record=(ctypes.c_uint8*RECORD)()
    for cp in chars:
        assert lib.render(cp,record),f'missing source glyph {cp:x}'
        records[cp]=bytes(record)
    chars=sorted(records)
    raw=[records[cp] for cp in chars]
    offsets=[0];blocks=b''
    for start in range(0,len(raw),BLOCK):
        blocks+=zlib.compress(b''.join(raw[start:start+BLOCK]),9);offsets.append(len(blocks))
    data=struct.pack('<4sIII',b'PIF1',len(chars),BASE,BLOCK)
    data+=struct.pack('<'+'H'*len(chars),*chars)+struct.pack('<'+'I'*len(offsets),*offsets)+blocks
    out.write_bytes(data)
    print(f'UI black font: {len(chars)} supplemental Han characters, {len(data)} bytes, at most {BLOCK*RECORD} bytes decoded per block')

if __name__=='__main__':main()
