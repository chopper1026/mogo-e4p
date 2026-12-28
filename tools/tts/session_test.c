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
static unsigned allocations,creates;
static board_speaker_step_t step;
static int speaker_err;
board_speaker_step_t board_speaker_failed_step(void){return step;}
static _Atomic unsigned writes,fetches,opens;
static unsigned counts[4];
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
void *heap_caps_malloc(size_t n,int caps){assert(caps);if(fail_alloc && ++allocations==(unsigned)fail_alloc)return NULL;return malloc(n);}
int network_service_acquire(int use,network_lease_t *l){assert(use==NETWORK_USE_TTS_WIFI);l->active=true;leases++;return 0;}
bool network_service_wait_ready_cancelable(network_lease_t *l,unsigned n,bool (*cb)(void)){assert(l->active && n && cb);return mode!=2;}
void network_service_release(network_lease_t *l){assert(l->active);l->active=false;leases--;}
int board_speaker_open(void){opens++;return mode==5?speaker_err:0;}
int board_speaker_write(const int16_t *pcm,size_t count,unsigned volume){assert(count<=240 && volume<=100);
    ++writes;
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
  for(int i=0;i<(mode==9?2300:mode==10?100:10);++i)
    if(!out->sink(data,TTS_OUTPUT,out->context))return TTS_FETCH_FAILED;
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
        assert(!leases && !tts_busy() && tts_state()==want[mode]);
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
    for(int i=1;i<=11;i++){
        allocations=creates=0;
        fail_alloc=i<=7 ? i : 0;
        fail_task=i>7 ? i-7 : 0;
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
}
