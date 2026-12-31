#include "tts.h"
#include "tts_provider.h"
#include "network_service.h"
#include "board_speaker.h"
#include "esp_heap_caps.h"
#include <pthread.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include <stdatomic.h>
// 用独立线程模拟合成与播放，检查释放、预读和听到的页序。
// Run synthesis and playback independently to verify cleanup, lookahead and audible page order.
static int mode,ps=1,fail_alloc,fail_task;
static atomic_uint allocations;
static unsigned creates;
static atomic_size_t live_bytes,peak_bytes;
static size_t reserved;
static atomic_bool wifi_ready,release_audio;
static atomic_uint responses;
static atomic_uint first_notice;
static board_speaker_step_t step;
static int speaker_err;
board_speaker_step_t board_speaker_failed_step(void){return step;}
static _Atomic unsigned writes,fetches,opens;
static unsigned counts[4];
static atomic_int_fast64_t time_us;
int64_t esp_timer_get_time(void){return atomic_load(&time_us);}
static atomic_bool second_ready;
static const char first[]="他终于明白，";
static const char second[]="明天会更好。然后他笑了。";
int esp_wifi_get_ps(int *previous){*previous=ps; return 0;}
int esp_wifi_set_ps(int next){ps=next; return 0;}
static _Atomic int tasks,leases;
typedef struct {void (*fn)(void*);void *arg;} Runner;
static void *run(void *r){
    Runner *p=r;
    p->fn(p->arg);
    free(p);
    tasks--;
    return NULL;
}
int create_task(void (*fn)(void*),void *arg) {
    if(fail_task && ++creates==(unsigned)fail_task)return 0;
    pthread_t thread;
    Runner *r=malloc(sizeof(*r));
    r->fn=fn;r->arg=arg;
    tasks++;
    assert(!pthread_create(&thread,NULL,run,r));
    pthread_detach(thread);
    return 1;
}
size_t tts_voice_count(void){return 9;}
bool tts_load_key(char *key){key[0]=0;return mode!=1;}
void tts_clear_key(char *key){memset(key,0,TTS_KEY_BYTES);}
void *heap_caps_malloc(size_t n,int caps) {
    assert(caps);
    if (++allocations==(unsigned)fail_alloc) return NULL;
    size_t *mem=malloc(sizeof(*mem)+n);
    assert(mem);
    *mem=n;
    size_t live=atomic_fetch_add(&live_bytes,n)+n;
    size_t peak=atomic_load(&peak_bytes);
    while (live>peak && !atomic_compare_exchange_weak(&peak_bytes,&peak,live)) {}
    return mem+1;
}
void heap_caps_free(void *p) {
    if (!p) return;
    size_t *mem=(size_t *)p-1;
    assert(atomic_fetch_sub(&live_bytes,*mem)>=*mem);
    free(mem);
}
int network_service_acquire(int use,network_lease_t *l){
    assert(use==NETWORK_USE_TTS_WIFI);
    reserved=live_bytes;
    wifi_ready=false;
    l->active=true;leases++;return 0;
}
bool network_service_wait_ready_cancelable(network_lease_t *l,unsigned n,bool (*cb)(void)){
    assert(l->active && n && cb);
    if(mode==11) {
        for(int i=0;i<10000 && !opens;++i) usleep(50);
        assert(opens && !fetches);
    }
    wifi_ready=mode!=2;
    return wifi_ready;
}
void network_service_release(network_lease_t *l){assert(l->active);l->active=false;leases--;}
int board_speaker_open(void){opens++;return mode==5?speaker_err:0;}
int board_speaker_write(const int16_t *pcm,size_t count,unsigned volume){assert(count<=240 && volume<=100);
    ++writes;
    if (mode>=18 && mode<=20 && !first_notice && tts_turn_due()) first_notice=writes;
    if (mode==13 || mode==16) {
        for(int i=0;i<10000 && !release_audio;++i) usleep(50);
        assert(release_audio);
    }
    if (mode==8 || mode==9 || mode==10) {
        for(size_t i=0;i<count;i++) {
            int k=pcm[i]-'A';
            assert(k>=0 && k<4);
            counts[k]++;
            if (k)assert(counts[k-1]==(mode==9?TTS_OUTPUT*2300u:mode==10?TTS_OUTPUT*100u:TTS_OUTPUT*10u));
        }
    }
    return mode==6?speaker_err:0;
}
void board_speaker_close(bool drain){(void)drain;}
tts_fetch_result_t tts_fetch(const char *key,unsigned voice,const char *text,size_t length,tts_clip_t *out,bool (*cancelled)(void)){
  assert(key && voice<9 && text && length && cancelled && out->stream && out->data);
  assert(wifi_ready && opens && out->data==out->stream->workspace);
  if(mode==3)return TTS_FETCH_FAILED;
  if(mode==4)return TTS_FETCH_TIMEOUT;
  if(mode==7)usleep(400);
  ++fetches;
  int16_t data[TTS_OUTPUT];
  int sample=text[0];
  if(mode==10) {
      const char *joined="他终于明白，明天会更好。";
      if(length==strlen(joined) && !memcmp(text,joined,length)){
          sample='A';
          for(unsigned i=0;i<10000 && !second_ready;i++)usleep(50);
          assert(second_ready);
      } else {
          assert(length==strlen("然后他笑了。") && !memcmp(text,"然后他笑了。",length));
          sample='B';
          second_ready=true;
      }
  }
  for (int i=0;i<TTS_OUTPUT;++i)data[i]=sample;
  if(mode==14 && sample=='B'){
      for(int i=0;i<10000 && !writes;++i)usleep(50);
      assert(writes);
  }
  if (mode==21 || mode==22) {
      if (sample=='A') {
          for (int i=0;i<10000 && !second_ready;++i) usleep(50);
          assert(second_ready);
      } else if (sample=='B') {
          assert(length==3 && !memcmp(text,"BC.",3));
      } else {
          assert(sample=='D' && (mode==22 || release_audio));
      }
  }
  if(mode==23) {
      // 验证送往云端的精排文本已剥离括号、图片占位符与遮盖块。
      // Verify outgoing rich-layout text has brackets, U+FFFC and redaction blocks stripped.
      const char *want="三大文明死敌\n明天就是实行，计划的日子了。";
      assert(length==strlen(want) && !memcmp(text,want,length));
  }
  int blocks=mode==9 || mode==16 ? 2300 : mode==10 ? 100 : mode==11 ? 250 : mode==17 ? 500 :
             mode==12 ? 26 : mode==13 ? 400 : mode==15 ? 2666 : mode==24 ? 100 : 10;
  if (mode==18 || mode==19) blocks=100;
  if (mode==20) blocks=50;
  if (mode==21 || mode==22) blocks=sample=='B' ? 900 : mode==22 ? 300 : 125;
  for(int i=0;i<blocks;++i) {
    if(mode==11 && i==249){usleep(2500);assert(!writes);}
    if((mode==17 || (mode==22 && sample=='A')) && i==249) time_us=9000000;
    if(mode==17 && i==499){usleep(2500);assert(!writes);}
    if(!out->sink(data,TTS_OUTPUT,out->context))return TTS_FETCH_FAILED;
  }
  if ((mode==21 || mode==22) && sample=='B') {
      second_ready=true;
      for (int i=0;i<10000 && !release_audio;++i) usleep(50);
      assert(release_audio);
  }
  if(mode==11 || mode==17) {
      for(int i=0;i<10000 && !writes;++i)usleep(50);
      assert(writes);
  }
  if(mode==15) {
      assert(out->sink(data,256,out->context));
      assert(!out->sink(data,1,out->context));
  }
  ++responses;
  return TTS_FETCH_OK;
}
int main(void){
    static const char page[]="The sun rose over the river. The birds were singing in the trees. The children ran down the hill. The day was warm. More text on this page.";
    tts_state_t want[]={TTS_DONE,TTS_KEY_ERROR,TTS_WIFI_ERROR,TTS_SOURCE_ERROR,TTS_TIMEOUT,TTS_I2S_ERROR,TTS_WRITE_ERROR,TTS_IDLE};
    for(int i=0;i<50;i++)for(mode=0;mode<8;mode++) {
        step=mode==6 ? SPEAKER_WRITE : SPEAKER_I2S;
        speaker_err=ESP_FAIL;
        tts_start(page,strlen(page));
        tts_prefetch_page(NULL,0);
        if(mode==7)tts_stop();
        while(tasks){if(tts_turn_due())tts_finish_book();usleep(40);}
        assert(!leases && !tts_busy() && tts_state()==want[mode] && !live_bytes);
    }
    puts("PASS 400 session lifecycles");
    const struct {board_speaker_step_t step; int err; tts_state_t expected;} errors[]={
        {SPEAKER_MODE,ESP_ERR_TIMEOUT,TTS_MODE_TIMEOUT},
        {SPEAKER_UART,ESP_ERR_INVALID_STATE,TTS_UART_ERROR},
        {SPEAKER_AMP,ESP_FAIL,TTS_AMP_ERROR},
        {SPEAKER_I2S,ESP_ERR_NO_MEM,TTS_AUDIO_NO_MEMORY},
        {SPEAKER_WRITE,ESP_ERR_TIMEOUT,TTS_WRITE_TIMEOUT},
    };
    for(unsigned i=0;i<sizeof(errors)/sizeof(*errors);++i){
        step=errors[i].step;
        fetches=0;
        speaker_err=errors[i].err;
        mode=step==SPEAKER_WRITE ? 6 : 5;
        tts_start("A",1);
        tts_prefetch_page(NULL,0);
        while(tasks)usleep(40);
        assert(!leases && ps==1 && !tts_busy() && tts_state()==errors[i].expected);
        assert(fetches==(mode==5 ? 0u : 1u));
    }
    mode=0;
    for(int i=1;i<=9;i++){
        allocations=creates=0;
        fail_alloc=i<=5 ? i : 0;
        fail_task=i>5 ? i-5 : 0;
        tts_start("A",1);
        tts_prefetch_page(NULL,0);
        while(tasks)usleep(40);
        assert(!leases && !tts_busy() && ps==1 && tts_state()==TTS_NO_MEMORY);
    }
    fail_task=0;
    puts("PASS speaker preflight before requests, write timeout, buffer and task allocation failures");
    for(mode=8;mode<=9;mode++){
        memset(counts,0,sizeof(counts));opens=0;writes=0;fetches=0;
        tts_start("A",1);
        tts_prefetch_page("B",1);
        tts_prefetch_page("C",1);
        int turns=0;
        while(tasks){
            if(tts_turn_due()) {
                assert(turns<4);
                if(turns==0){assert(fetches<=2);tts_page_advanced("B",1);tts_prefetch_page("C",1);}
                else if(turns==1){tts_page_advanced("C",1);tts_prefetch_page(NULL,0);}
                else if(turns==2){tts_page_advanced("D",1);tts_prefetch_page(NULL,0);}
                else tts_finish_book();
                turns++;
            }
            usleep(40);
        }
        for(int i=0;i<4;i++)assert(counts[i]==(mode==9?TTS_OUTPUT*2300u:TTS_OUTPUT*10u));
        assert(turns==4 && opens==1 && ps==1 && fetches==4 && !leases && tts_state()==TTS_DONE);
    }
    mode=10;
    memset(counts,0,sizeof(counts));opens=0;fetches=0;
    tts_start(first,strlen(first));
    tts_prefetch_page(second,strlen(second));
    int turns=0;
    while(tasks){
        if(tts_turn_due()) {
            if(!turns) { tts_page_advanced(second,strlen(second));tts_prefetch_page(NULL,0); }
            else tts_finish_book();
            ++turns;
        }
        usleep(40);
    }
    assert(turns==2 && fetches==2 && second_ready && opens==1 && !leases && tts_state()==TTS_DONE);
    assert(counts[0]==TTS_OUTPUT*100 && counts[1]==TTS_OUTPUT*100);
    puts("PASS cross-page sentence, reordered parallel responses, no skipped or repeated audio");
    mode=8;
    for(int i=0;i<2;i++){
        tts_start("A",1);tts_prefetch_page("B",1);
        while(!tts_turn_due())usleep(50);
        if(i==0)tts_page_advanced("C",1);
        else tts_stop();
        while(tasks)usleep(50);
        assert(!leases && !tts_busy() && tts_state()==TTS_IDLE && ps==1);
    }
    puts("PASS 4 pages, 1 ahead, streaming, ring wrap, chapter wait, mismatched page, cancel, Wi-Fi restore");

    // 句级暂停/断点续播与单路验证测试。/ Phrase-level pause/resume and single-lane verify tests.
    mode=0;
    fetches=0;
    opens=0;
    static const char multi[]="First sentence here with enough words to fill one batch easily and cleanly. "
                              "Second sentence starts right here and should be resumed cleanly. "
                              "Third sentence finishes the page.";
    tts_set_defaults(2, 60);
    assert(tts_voice()==2 && tts_volume()==60);
    tts_start_at(multi, strlen(multi), 76);
    tts_prefetch_page(NULL, 0);
    while(tasks && tts_state()!=TTS_PLAYING) usleep(40);
    assert(tts_resume_offset()==76);
    tts_pause();
    while(tasks) usleep(40);
    assert(!leases && !tts_busy() && tts_state()==TTS_PAUSED && tts_resume_offset()==76 && ps==1);
    tts_clear_state();
    assert(tts_state()==TTS_IDLE);

    // 单路试播验证：无需预读或翻页回调，自动播完即 TTS_DONE。
    // Single-lane verify clip: completes to TTS_DONE without prefetch or turn callbacks.
    fetches=0;
    opens=0;
    tts_start_verify();
    while(tasks) usleep(40);
    assert(!leases && !tts_busy() && fetches==1 && opens==1 && tts_state()==TTS_DONE && ps==1);
    puts("PASS phrase pause/resume offset and single-lane verify");

    // 首次收到翻页请求时记录 15 ms 写入序号，再由主线程确认。
    // Observe the first pending turn in 15 ms writes before the UI thread acknowledges it.
    for (mode=18;mode<=20;++mode) {
        first_notice=writes=fetches=0;
        tts_start("A.",2);
        if (mode==19) tts_prefetch_page(NULL,0);
        else tts_prefetch_page("B.",2);
        unsigned turns=0;
        while (tasks) {
            if (first_notice && tts_turn_due()) {
                if (!turns && mode!=19) {
                    tts_page_advanced("B.",2);
                    tts_prefetch_page(NULL,0);
                } else tts_finish_book();
                ++turns;
            }
            usleep(40);
        }
        assert(first_notice==(mode==18 ? 106u : mode==19 ? 132u : 52u));
        assert(turns==(mode==19 ? 1u : 2u) && writes==(mode==18 ? 320u : 160u));
        assert(!leases && !live_bytes && tts_state()==TTS_DONE);
    }
    puts("PASS prefetched turn lead, unchanged chapter and short-page lead");

    // 跨页句暂存了 21.6 秒音频。在正常网络延后第三次请求，在慢网保留并发。
    // Stage 21.6 seconds in a split phrase. Defer request three on a normal link and overlap it on a slow one.
    for (mode=21;mode<=22;++mode) {
        char text[81];
        memset(text,'A',79);
        text[79]='.';
        text[80]='B';
        time_us=0;
        second_ready=release_audio=false;
        writes=fetches=responses=0;
        tts_start(text,sizeof(text));
        tts_prefetch_page("C.D.",4);
        for (int i=0;i<10000 && responses<(mode==21 ? 1u : 2u);++i) usleep(50);
        assert(second_ready && responses==(mode==21 ? 1u : 2u));
        if (mode==21) usleep(5000);
        assert(!writes && fetches==(mode==21 ? 2u : 3u));
        release_audio=true;
        unsigned turns=0;
        while (tasks) {
            if (tts_turn_due()) {
                if (!turns) {
                    tts_page_advanced("C.D.",4);
                    tts_prefetch_page(NULL,0);
                } else tts_finish_book();
                ++turns;
            }
            usleep(40);
        }
        assert(turns==2 && fetches==3 && writes==(mode==21 ? 1840u : 2400u));
        assert(!leases && !live_bytes && tts_state()==TTS_DONE);
    }
    time_us=0;
    puts("PASS staged cross-page samples, normal and slow-link refill");

    for (mode=11;mode<=17;++mode) {
        assert(!live_bytes);
        allocations=peak_bytes=0;
        writes=opens=fetches=responses=0;
        release_audio=false;
        fail_alloc=mode==12 ? 6 : 0;
        char long_page[8*TTS_PHRASE_CHARS];
        memset(long_page,'A',sizeof(long_page));
        if(mode==13)tts_start(long_page,sizeof(long_page));
        else tts_start("A.",2);
        if(mode==14)tts_prefetch_page("B.",2);
        else tts_prefetch_page(NULL,0);
        if(mode==13 || mode==16) {
            for(int i=0;i<10000 && (responses<(mode==13?2u:1u) || !writes);++i)usleep(50);
            assert(responses==(mode==13?2u:1u) && writes);
            usleep(5000);
            assert(fetches==responses);
            if (mode==16) tts_stop();
            release_audio=true;
        }
        unsigned boundaries=0;
        while(tasks) {
            if(tts_turn_due()) {
                if (mode==14 && !boundaries) {
                    assert(tts_pages_match("A.",2,"B.",2));
                    assert(!tts_pages_match("A.",2,"C.",2));
                    assert(!tts_pages_match("X.",2,"B.",2));
                    tts_page_advanced("B.",2);
                    tts_prefetch_page(NULL,0);
                } else tts_finish_book();
                ++boundaries;
            }
            usleep(40);
        }
        assert(!leases && !tts_busy() && !live_bytes && ps==1);
        assert(tts_state()==(mode==12?TTS_NO_MEMORY:mode==16?TTS_IDLE:TTS_DONE));
        assert(reserved<400000);
        // 六秒短句的分片随用随分配，连同两个流工作区和队列控制在 600 KB 内。
        // A six-second clip including both stream workspaces and the queue must fit in 600 KB.
        if(mode==11) assert(writes==400 && peak_bytes<600000);
        if(mode==17) assert(writes==800);
        if(mode==13) assert(fetches==8 && writes==5120);
        if(mode==14) assert(boundaries==2);
        if(mode==15) assert(writes==(64*16000+239)/240);
    }
    puts("PASS bounded audio memory, prefetch, cancellation and chunk cleanup");

    // 精排对话框净化与纯图/纯符号页跳过（零 HTTP 请求）。
    // Rich-layout box sanitization and skipping image/symbol-only pages with zero fetches.
    mode=23;
    fetches=writes=0;
    const char *box_page="\xef\xbf\xbc\n——\n[【三大文明死敌】]\n[明天就是实行███计划的日子了。]\n";
    const char *empty_page="\xef\xbf\xbc\n——\n***\n";
    tts_start(box_page,strlen(box_page));
    tts_prefetch_page(empty_page,strlen(empty_page));
    unsigned box_turns=0;
    while (tasks) {
        if (tts_turn_due()) {
            if (!box_turns) {
                tts_page_advanced(empty_page,strlen(empty_page));
                tts_prefetch_page(NULL,0);
            } else tts_finish_book();
            ++box_turns;
        }
        usleep(40);
    }
    assert(box_turns==2 && fetches==1 && writes>0 && !leases && !live_bytes && tts_state()==TTS_DONE);
    puts("PASS rich-layout sanitization and empty-page zero-fetch skip");

    // 倍速实时生效：2.0× 输出约减半，0.8× 输出约增至 1.25 倍，且释放干净。
    // Live speed playback: ~0.5x writes at 2.0x and ~1.25x writes at 0.8x with clean release.
    mode=24;
    unsigned writes_100=0, writes_200=0, writes_80=0;
    const unsigned spds[]={100,200,80};
    for (unsigned s=0;s<3;++s) {
        tts_set_speed(spds[s]);
        assert(tts_speed()==spds[s]);
        writes=fetches=0;
        tts_start("A.",2);
        tts_prefetch_page(NULL,0);
        while (tasks) {
            if (tts_turn_due()) tts_finish_book();
            usleep(40);
        }
        assert(fetches==1 && !leases && !live_bytes && tts_state()==TTS_DONE);
        if (spds[s]==100) writes_100=writes;
        else if (spds[s]==200) writes_200=writes;
        else writes_80=writes;
    }
    assert(writes_100==160u && writes_200>=75u && writes_200<=90u && writes_80>=190u && writes_80<=210u);
    tts_set_speed(100);
    puts("PASS live 2.0x / 0.8x speed scaling and cleanup");
}
