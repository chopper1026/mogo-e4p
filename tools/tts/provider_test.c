// 使用分片响应测试小米请求、取消和清理。/ Exercise MiMo requests, cancellation and cleanup with fragmented responses.
#include "tts_provider.h"
#include "tts.h"
#include "network_http.h"
#include "esp_timer.h"
#include "cJSON.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct FakeHttp {
    esp_http_client_config_t cfg;
    int status, opens, closes, step, stalls, posts, read_ms;
    size_t used;
    bool stop, cancel_on_read, slow, auth;
    const char *mime,*wire,*voice;
    int64_t now;
} http;
static uint8_t data[TTS_CLIP_BYTES];
static tts_clip_t clip;
static tts_stream_buffer_t workspace;
static const char text[]="小米\n\"测试\"\\";
#define START "data: {\"choices\":[{\"delta\":{\"audio\":{\"data\":\""
#define END "\"}}}]}\r\n\r\n"
#define STOP "data: {\"choices\":[{\"finish_reason\":\"stop\"}]}\n\n"
#define DONE "data: [DONE]\n\n"
#define GOOD ": note\r\n\r\n" START "AQIDBA==" END START "BQY=" END STOP DONE

int64_t esp_timer_get_time(void) { return http.now; }
static bool cancelled(void) { return http.stop; }
void *heap_caps_malloc(size_t n,int caps) { (void)caps;return malloc(n); }
int esp_crt_bundle_attach(void *ctx) { (void)ctx; return ESP_OK; }
esp_http_client_handle_t network_http_client_init(const esp_http_client_config_t *cfg,
    network_bearer_t bearer, network_http_session_t *session, esp_err_t *error) {
    assert(session && error && bearer==NETWORK_BEARER_WIFI);
    assert(cfg->disable_auto_redirect && !cfg->skip_cert_common_name_check);
    assert(!strcmp(cfg->url,"https://api.xiaomimimo.com/v1/chat/completions"));
    assert(!cfg->common_name && cfg->crt_bundle_attach==esp_crt_bundle_attach);
    assert(cfg->tls_dyn_buf_strategy==HTTP_TLS_DYN_BUF_RX_STATIC);
    assert(cfg->buffer_size==(int)sizeof(workspace.rx));
    http.cfg=*cfg;
    ++http.opens;
    return &http;
}
int esp_http_client_set_header(esp_http_client_handle_t c,const char *k,const char *v) {
    assert(c->cfg.method==HTTP_METHOD_POST);
    if (!strcmp(k,"api-key")) c->auth=!strcmp(v,"test-only");
    else if (!strcmp(k,"Accept-Encoding")) assert(!strcmp(v,"identity"));
    else assert(!strcmp(k,"Content-Type") && !strcmp(v,"application/json"));
    return ESP_OK;
}
int esp_http_client_open(esp_http_client_handle_t c,int n) { assert(n>0 && c->auth);return ESP_OK; }
int esp_http_client_write(esp_http_client_handle_t c,const char *s,int n) {
    assert(++c->posts==1);
    assert(n==(int)strlen(s) && !strstr(s,"test-only"));
    cJSON *obj=cJSON_Parse(s);
    cJSON *audio=cJSON_GetObjectItem(obj,"audio");
    cJSON *msg=cJSON_GetArrayItem(cJSON_GetObjectItem(obj,"messages"),0);
    assert(!strcmp(cJSON_GetObjectItem(obj,"model")->valuestring,"mimo-v2.5-tts"));
    assert(!strcmp(cJSON_GetObjectItem(audio,"voice")->valuestring,c->voice));
    assert(!strcmp(cJSON_GetObjectItem(audio,"format")->valuestring,"pcm16"));
    assert(!strcmp(cJSON_GetObjectItem(msg,"role")->valuestring,"assistant"));
    assert(!strcmp(cJSON_GetObjectItem(msg,"content")->valuestring,text));
    assert(cJSON_IsTrue(cJSON_GetObjectItem(obj,"stream")));
    cJSON_Delete(obj);
    return n;
}
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t c) {
    esp_http_client_event_t e={HTTP_EVENT_ON_HEADER,c->cfg.user_data,"Content-Type",(char*)c->mime};
    assert(c->cfg.event_handler(&e)==ESP_OK);
    return 0;
}
int esp_http_client_get_status_code(esp_http_client_handle_t c) { return c->status; }
int esp_http_client_set_timeout_ms(esp_http_client_handle_t c,int n) {
    assert(c && n>0 && n<=500);
    c->read_ms=n;
    return ESP_OK;
}
int esp_http_client_read(esp_http_client_handle_t c,char *buf,int n) {
    assert(n>0 && n<=4096);
    if (c->used && c->stalls>0) {
        --c->stalls;
        c->now+=c->read_ms*1000;
        return -ESP_ERR_HTTP_EAGAIN;
    }
    if (n>c->step) n=c->step;
    size_t remaining=strlen(c->wire)-c->used;
    if ((size_t)n>remaining) n=(int)remaining;
    memcpy(buf,c->wire+c->used,n);
    c->used+=n;
    if (c->cancel_on_read) c->stop=true;
    if (c->slow) c->now+=36000000;
    return n;
}
int esp_http_client_cleanup(esp_http_client_handle_t c) { ++c->closes; return ESP_OK; }

static void reset(const char *wire) {
    http=(struct FakeHttp){.status=200,.step=37,.wire=wire,.mime="text/event-stream; charset=utf-8",.voice="茉莉"};
    clip=(tts_clip_t){.data=data,.capacity=sizeof(data),.stream=&workspace};
}
static void check(unsigned i,tts_fetch_result_t want) {
    assert(tts_fetch("test-only",i,text,strlen(text),&clip,cancelled)==want);
    assert(http.opens==http.closes);
    if (want!=TTS_FETCH_OK) assert(!clip.size);
}
static size_t samples,early;
static bool streaming_pcm(const int16_t *pcm,size_t count,void *ctx) {
    assert(ctx==&http && pcm && count<=TTS_OUTPUT);
    samples+=count;
    if (http.used<strlen(http.wire)) early+=count;
    return true;
}

int main(void) {
    const char *voices[]={"茉莉","冰糖","苏打","白桦","Chloe","Mia","Milo","Dean","mimo_default"};
    assert(tts_voice_count()==9 && !tts_voice_label(9));
    for (unsigned i=0; i<9; ++i) {
        reset(GOOD);
        http.voice=voices[i];
        http.step=1<<i;
        check(i,TTS_FETCH_OK);
        assert(clip.size==6 && !memcmp(clip.data,"\1\2\3\4\5\6",6));
    }
    reset(GOOD); check(9,TTS_FETCH_FAILED);assert(!http.opens);
    reset(GOOD); http.stop=true;check(0,TTS_FETCH_FAILED);assert(!http.opens);
    reset(GOOD); http.cancel_on_read=true;check(0,TTS_FETCH_FAILED);
    reset(GOOD); http.slow=true;check(0,TTS_FETCH_TIMEOUT);
    reset(GOOD); http.stalls=24;check(0,TTS_FETCH_OK);assert(http.posts==1);
    reset(GOOD); http.stalls=25;check(0,TTS_FETCH_TIMEOUT);assert(http.posts==1);
    reset(GOOD); clip.stream=NULL;check(0,TTS_FETCH_FAILED);assert(!http.opens);
    reset(GOOD); http.status=504;check(0,TTS_FETCH_TIMEOUT);
    for (int i=0;i<100;i++) {
        reset(GOOD); http.status=503;check(0,TTS_FETCH_FAILED);
        reset(GOOD); check(0,TTS_FETCH_OK);
    }
    reset(GOOD); clip.capacity=5;check(0,TTS_FETCH_FAILED);
    reset(GOOD); http.status=302;check(0,TTS_FETCH_FAILED);
    reset(GOOD); http.status=401;check(0,TTS_FETCH_KEY);
    reset(GOOD); http.status=429;check(0,TTS_FETCH_LIMIT);
    reset(GOOD); http.mime="application/json";check(0,TTS_FETCH_FAILED);
    reset(START "AB==" END STOP DONE);check(0,TTS_FETCH_FAILED);
    reset(START "!23=" END STOP DONE);check(0,TTS_FETCH_FAILED);
    reset(START "AQI=" END DONE);check(0,TTS_FETCH_FAILED);
    reset(START "AQI=" END STOP);check(0,TTS_FETCH_FAILED);
    reset("data: {\"error\":{}}\n" GOOD);check(0,TTS_FETCH_FAILED);
    char *longline=malloc(150000);
    assert(longline);
    for(int n=40960;n<=140000;n+=99200) {
        strcpy(longline,START);
        memset(longline+strlen(START),'A',n);
        strcpy(longline+strlen(START)+n,END STOP DONE);
        reset(longline);
        http.step=4096;
        check(0,n==40960 ? TTS_FETCH_OK : TTS_FETCH_FAILED);
        if(n==40960) assert(clip.size==30720);
    }
    // 让两个 SSE 事件在非采样边界拆分，首帧必须在结束标志前交给播放器。
    // Split on an odd byte and require output before the completion marker.
    strcpy(longline,START);
    memset(longline+strlen(START),'A',4096);
    strcpy(longline+strlen(START)+4096,"AA==" END START "AA==" END STOP DONE);
    reset(longline);
    clip.sink=streaming_pcm;
    clip.context=&http;
    check(0,TTS_FETCH_OK);
    assert(!clip.size && samples==tts_sample_count(3074) && early>0);
    // 真机会复用行缓存，验证奇数字节尾部跨长行后仍完整。/ Exercise the shared device buffer across an odd tail.
    strcpy(longline,START "AQ==" END START);
    size_t prefix=strlen(longline);
    memset(longline+prefix,'A',130000);
    strcpy(longline+prefix+130000,END START "Ag==" END STOP DONE);
    reset(longline);
    http.step=4096;
    clip.data=workspace.workspace;
    clip.capacity=sizeof(workspace.workspace);
    clip.sink=streaming_pcm;
    clip.context=&http;
    samples=early=0;
    check(0,TTS_FETCH_OK);
    assert(!clip.size && samples==tts_sample_count(97502));
    free(longline);

    // 密钥清洗、脱敏、原子保存与删除测试。/ Key sanitize, mask, atomic save and delete tests.
    char cleaned[TTS_KEY_BYTES];
    char masked[TTS_KEY_MASK_BYTES];
    assert(tts_key_sanitize("  Bearer sk-abc123456789xyz \r\n", 30, cleaned));
    assert(!strcmp(cleaned, "sk-abc123456789xyz"));
    assert(tts_key_mask(cleaned, masked) && !strcmp(masked, "sk-****9xyz"));
    assert(!tts_key_sanitize("bad-key-12345678", 16, cleaned));
    assert(!tts_key_sanitize("sk-short", 8, cleaned));
    assert(!tts_key_sanitize("sk-invalid key!", 15, cleaned));
    assert(!tts_key_configured(masked) && !masked[0]);
    assert(tts_key_save("  bearer sk-firstKey987654  \n", 29, masked));
    assert(!strcmp(masked, "sk-****7654"));
    assert(tts_key_configured(masked) && !strcmp(masked, "sk-****7654"));
    assert(tts_load_key(cleaned) && !strcmp(cleaned, "sk-firstKey987654"));
    // 覆盖已有文件。/ Overwrite an existing key file cleanly.
    assert(tts_key_save("sk-secondKey1234", 16, masked));
    assert(!strcmp(masked, "sk-****1234"));
    assert(tts_load_key(cleaned) && !strcmp(cleaned, "sk-secondKey1234"));
    tts_clear_key(cleaned);
    assert(tts_key_delete());
    assert(!tts_key_configured(masked));
    assert(tts_key_delete());

    puts("MiMo nine voices, SSE and key store tests PASS");
}
