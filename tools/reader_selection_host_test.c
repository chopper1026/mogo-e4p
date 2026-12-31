/* SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-License-Identifier: GPL-3.0-only
 * 中文：真实 UTF-8 选区的正反向、跨行、上限与字格命中测试。
 * English: Actual UTF-8 selection tests for reverse/cross-line ranges, limits and cell hits. */
#include "reader_selection.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
    const char *text="踽踽独行\n𠮷\xEF\xB8\x80";
    book_layout_glyph_t g[]={{0,3,10,10,20,20},{3,3,30,10,20,20},{6,3,10,40,20,20},{9,3,30,40,20,20},
        {13,4,10,70,20,20},{17,3,30,70,1,20}};
    reader_selection_t s={0};
    assert(!reader_selection_begin(&s,text,strlen(text),g,6,0,1,2,2));
    assert(reader_selection_begin(&s,text,strlen(text),g,6,0,1,15,15));assert(!strcmp(s.query,"踽"));
    assert(reader_selection_move(&s,text,strlen(text),g,6,45,45));assert(!strcmp(s.query,"踽踽独行"));
    reader_selection_cancel(&s);assert(!s.active);
    assert(reader_selection_begin(&s,text,strlen(text),g,6,0,1,45,45));
    assert(reader_selection_move(&s,text,strlen(text),g,6,15,15));assert(!strcmp(s.query,"踽踽独行"));
    assert(reader_selection_begin(&s,text,strlen(text),g,6,0,1,15,75));assert(!strcmp(s.query,"𠮷\xEF\xB8\x80"));
    assert(reader_selection_begin(&s,text,strlen(text),g,6,0,1,30,75));assert(!strcmp(s.query,"𠮷\xEF\xB8\x80"));
    assert(reader_selection_utf8("\xf4\x8f\xbf\xbf",4)==1);
    char one[READER_SELECTION_BYTES+1];
    size_t next=reader_selection_character("𠮷\xEF\xB8\x80踽",0,one);
    assert(next==7&&!strcmp(one,"𠮷\xEF\xB8\x80"));
    assert(reader_selection_character("𠮷\xEF\xB8\x80踽",next,one)==10&&!strcmp(one,"踽"));
    assert(reader_selection_character("　\n踽",0,one)==7&&!strcmp(one,"踽"));
    const char *invalid[]={"\xc0\xaf","\xed\xa0\x80","\xf4\x90\x80\x80","\xe4\xb8"};
    for(unsigned i=0;i<4;++i)assert(!reader_selection_utf8(invalid[i],strlen(invalid[i])));
    char many[34];memset(many,'a',33);many[33]=0;book_layout_glyph_t cells[33];
    for(int i=0;i<33;++i)cells[i]=(book_layout_glyph_t){i,1,i*5,0,5,10};
    // 33 个连续英文字母起选即扩选整词，允许划线但超出查词 32 标量上限（dict_eligible=false）。
    // A 33-letter English word selects in full for highlighting with dict_eligible=false.
    assert(reader_selection_begin(&s,many,33,cells,33,1,2,1,1));
    assert(!s.dict_eligible && s.query[0]==0);
    uint32_t r0=0,r1=0;
    assert(reader_selection_range(&s,cells,33,&r0,&r1) && r0==0 && r1==33);
    s.extend_word=false;
    assert(reader_selection_move(&s,many,33,cells,33,158,1) && s.dict_eligible && strlen(s.query)==32);
    // 命中测试与按范围选中已有划线。/ Hit byte lookup and programmatic range selection.
    uint32_t hit_off=0;
    assert(reader_selection_hit_byte(cells,33,12,5,&hit_off) && hit_off==2);
    assert(!reader_selection_hit_byte(cells,33,999,999,&hit_off));
    assert(reader_selection_select_range(&s,many,33,cells,33,1,2,2,10) && s.dict_eligible && strlen(s.query)==8);
    // 只保留原文区间。反向越页、跨行和变体选择符在三页间往返后仍为一条。
    // Retain source offsets across three pages, including a reverse turn, a line break and a variation selector.
    assert(reader_selection_select_range(&s,text,strlen(text),g+2,2,1,1,6,9));
    assert(reader_selection_turn(&s,text,strlen(text),g,2,0,1));
    assert(s.start==3 && s.end==9 && s.after && !s.before && !s.dict_eligible);
    assert(reader_selection_move(&s,text,strlen(text),g,2,15,15) && s.start==0 && s.end==9);
    assert(reader_selection_turn(&s,text,strlen(text),g+2,2,1,1));
    assert(reader_selection_turn(&s,text,strlen(text),g+4,2,2,2));
    assert(s.start==0 && s.end==strlen(text) && s.before && !s.after && !s.query[0]);
    assert(reader_selection_turn(&s,text,strlen(text),g+2,2,1,2));
    assert(s.before && s.after && s.start==0 && s.end==strlen(text));
    assert(!reader_selection_turn(&s,text,strlen(text),NULL,0,0,2));
    assert(!reader_selection_turn(&s,text,strlen(text),g,2,4,2));
    assert(s.page==1 && s.start==0 && s.end==strlen(text));

    const char *phrase="中take off, don’t well‑being中";
    book_layout_glyph_t latin[40]; size_t count=0;
    for(size_t at=0;at<strlen(phrase);) {
        size_t n=(unsigned char)phrase[at]<128?1:3;
        latin[count]=(book_layout_glyph_t){at,n,count*10,10,10,10};
        at+=n; ++count;
    }
    assert(reader_selection_begin(&s,phrase,strlen(phrase),latin,count,3,2,32,12));
    assert(!strcmp(s.query,"take")&&!reader_selection_move(&s,phrase,strlen(phrase),latin,count,32,12));
    assert(reader_selection_move(&s,phrase,strlen(phrase),latin,count,82,12)&&!strcmp(s.query,"take off"));
    assert(reader_selection_begin(&s,phrase,strlen(phrase),latin,count,3,2,72,12)&&!strcmp(s.query,"off"));
    assert(reader_selection_move(&s,phrase,strlen(phrase),latin,count,12,12)&&!strcmp(s.query,"take off"));
    assert(reader_selection_begin(&s,phrase,strlen(phrase),latin,count,3,2,112,12)&&!strcmp(s.query,"don’t"));
    s.extend_word=false;
    assert(reader_selection_move(&s,phrase,strlen(phrase),latin,count,132,12)&&!strcmp(s.query,"don"));
    assert(reader_selection_begin(&s,phrase,strlen(phrase),latin,count,3,2,182,12)&&!strcmp(s.query,"well‑being"));
    // 选区只能扩到本页字格，不能从章节原文扩入邻页。/ Expand only over visible cells, not chapter bytes outside the page.
    assert(reader_selection_begin(&s,phrase,strlen(phrase),latin+2,3,4,2,32,12)&&!strcmp(s.query,"ake"));
    assert(reader_selection_english_key("《  Don’t! 》",one)&&!strcmp(one,"don't"));
    assert(reader_selection_english_key("Ｔ Take 　\nOFF！",one)==false);
    assert(reader_selection_english_key(" Take 　\nOFF！",one)&&!strcmp(one,"take off"));
    assert(reader_selection_english_key("Élan well‑being",one)&&!strcmp(one,"élan well-being"));
    assert(!reader_selection_english_key("take…off",one));
    assert(!reader_selection_english_key("中hello",one));
    assert(!reader_selection_english_key("123",one));
    // 跨行查词忽略软连字符，选区仍覆盖原始字节。/ Ignore a soft hyphen in a wrapped lookup but include it in the source selection.
    const char *wrapped="inter\xc2\xadnational";
    for(unsigned i=0;i<13;++i)latin[i]=(book_layout_glyph_t){i+(i>=5?2:0),1,(i<5?i:i-5)*10,i<5?0:12,10,10};
    for(int y=1;y<=13;y+=12){
        assert(reader_selection_begin(&s,wrapped,strlen(wrapped),latin,13,0,1,2,y));
        assert(reader_selection_range(&s,latin,13,&r0,&r1) && r0==0 && r1==strlen(wrapped));
        assert(reader_selection_english_key(s.query,one) && !strcmp(one,"international"));
    }
    puts("PASS: actual UTF-8 selection, exact/reverse/cross-line ranges, extension codepoint, variation cluster and bounded rejection");
}
