// 分句边界、解码和取消回归。/ Phrase boundaries, decode and cancellation regressions.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "tts_audio.h"

static size_t total;
static bool audible;
static uint32_t checksum;
static bool sink(const int16_t *p, size_t n, void *ctx) {
    assert(n && n<=576);
    total += n;
    for (size_t i=0;i<n;++i) checksum=(checksum^(uint16_t)p[i])*16777619u;
    for (size_t i=0;i<n;++i) audible |= p[i]>128 || p[i]<-128;
    return ctx==NULL;
}
int main(void) {
    assert(!tts_phrase("",0) && !tts_phrase("\x80",1) && !tts_phrase("\xed\xa0\x80",3));
    assert(!tts_phrase("啊",2) && !tts_phrase("\xf4\x90\x80\x80",4));
    const char *text="小路两旁的灯刚刚亮起来，山顶的风很大。下一句";
    assert(tts_phrase(text,strlen(text))==strlen(text));
    const char *batch="This is a short sentence. Here is another one. This last sentence is longer than one chunk.";
    assert(tts_phrase(batch,strlen(batch))==strlen(batch));
    const char *longer="Here is the complete first sentence. The second one contains many more words that would place its end beyond the hard limit.";
    assert(tts_phrase(longer,strlen(longer))==strlen("Here is the complete first sentence."));
    char buf[400];
    for(int i=0;i<100;++i) memcpy(buf+4*i,"🌧",4);
    assert(tts_phrase(buf,sizeof(buf))==400 && tts_phrase(buf+304,96)==96);
    assert(tts_continuation("灯光",6,"亮了。下一句",18)==9);
    assert(!tts_continuation("亮了。",9,"下一句",9));
    assert(!tts_continuation("灯光",6,"\x80",1));
    assert(tts_continuation("There",5," is rain. Next",14)==9);
    uint8_t raw[2400]={0};
    for (size_t n=2; n<=sizeof(raw); n+=2) {
        total=0;
        assert(tts_decode(raw,n,sink,NULL));
        assert(total==tts_sample_count(n));
    }
    total=0;
    assert(tts_decode(raw,sizeof(raw),sink,NULL) && total==800);
    total=0;

    // 用原始 61 抽头参考值校验两相、饱和与跨帧历史。/ Verify both phases, clipping and frame history against the 61-tap reference.
    for (size_t i=0;i<sizeof(raw)/2;++i) {
        uint16_t sample=(uint16_t)(i*48271u+32768u);
        raw[i*2]=(uint8_t)sample;
        raw[i*2+1]=(uint8_t)(sample>>8);
    }
    checksum=2166136261u;
    assert(tts_decode(raw,sizeof(raw),sink,NULL) && checksum==0x9f0da9afu);
    assert(!tts_decode(raw,sizeof(raw),sink,raw));
    assert(!tts_decode(raw,3,sink,NULL));
    assert(!tts_sample_count(0) && !tts_sample_count(1));
    puts("MiMo PCM and phrase tests PASS");
}
