// 小米预置音色与直连请求。/ MiMo preset voices and direct speech requests.
#include "tts_provider.h"
#include "tts.h"
#include "network_http.h"
#include "esp_crt_bundle.h"
#include "esp_timer.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>

#ifndef TTS_KEY_FILE_PATH
#define TTS_KEY_FILE_PATH "/sdcard/mimo.key"
#endif
#ifndef TTS_KEY_TMP_PATH
#define TTS_KEY_TMP_PATH "/sdcard/mimo.key.tmp"
#endif

// 缩短流读取的取消检查间隔，保留整体空闲预算。/ Check cancellation sooner without shortening the idle budget.
enum { MAX_TEXT = TTS_PHRASE_BYTES, CONNECT_MS = 10000, READ_MS = 400, MAX_IDLE_US = 10000000 };
static const char *const names[] = {"茉莉","冰糖","苏打","白桦","Chloe","Mia","Milo","Dean","默认"};
size_t tts_voice_count(void) { return sizeof(names)/sizeof(*names); }
const char *tts_voice_label(size_t index) {
    return index < tts_voice_count() ? names[index] : NULL;
}

void tts_clear_key(char key[TTS_KEY_BYTES]) {
    volatile char *p = key;
    for (size_t i=0; i<TTS_KEY_BYTES; ++i) p[i]=0;
}

static bool key_chars_valid(const char *key, size_t n) {
    return n >= 11 && n < TTS_KEY_BYTES && !memcmp(key, "sk-", 3) &&
           strspn(key, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == n;
}

bool tts_key_sanitize(const char *raw, size_t raw_len, char out[TTS_KEY_BYTES]) {
    if (!out) return false;
    tts_clear_key(out);
    if (!raw || !raw_len) return false;
    size_t start = 0, end = raw_len;
    while (start < end && (raw[start] == ' ' || raw[start] == '\t' || raw[start] == '\r' || raw[start] == '\n'))
        ++start;
    while (end > start && (raw[end - 1] == ' ' || raw[end - 1] == '\t' || raw[end - 1] == '\r' || raw[end - 1] == '\n'))
        --end;
    // 兼容用户误复制 "Bearer sk-..." 的情况。/ Strip an accidental "Bearer " prefix.
    if (end - start >= 7 && !strncasecmp(raw + start, "bearer", 6) &&
        (raw[start + 6] == ' ' || raw[start + 6] == '\t')) {
        start += 7;
        while (start < end && (raw[start] == ' ' || raw[start] == '\t')) ++start;
    }
    size_t n = end - start;
    if (n < 11 || n >= TTS_KEY_BYTES) return false;
    memcpy(out, raw + start, n);
    out[n] = 0;
    if (key_chars_valid(out, n)) return true;
    tts_clear_key(out);
    return false;
}

bool tts_key_mask(const char *key, char out[TTS_KEY_MASK_BYTES]) {
    if (!out) return false;
    out[0] = 0;
    if (!key) return false;
    size_t n = strlen(key);
    if (!key_chars_valid(key, n)) return false;
    snprintf(out, TTS_KEY_MASK_BYTES, "sk-****%s", key + (n - 4));
    return true;
}

bool tts_load_key(char key[TTS_KEY_BYTES]) {
    tts_clear_key(key);
    FILE *f = fopen(TTS_KEY_FILE_PATH, "rb");
    if (!f) return false;
    size_t n = fread(key, 1, TTS_KEY_BYTES, f);
    bool ok = !ferror(f) && n < TTS_KEY_BYTES;
    fclose(f);
    while (n && (key[n - 1] == '\r' || key[n - 1] == '\n')) key[--n] = 0;
    if (ok && key_chars_valid(key, n)) return true;
    tts_clear_key(key);
    return false;
}

bool tts_key_configured(char masked_out[TTS_KEY_MASK_BYTES]) {
    if (masked_out) masked_out[0] = 0;
    char key[TTS_KEY_BYTES];
    bool ok = tts_load_key(key);
    if (ok && masked_out) ok = tts_key_mask(key, masked_out);
    tts_clear_key(key);
    return ok;
}

bool tts_key_save(const char *raw, size_t raw_len, char masked_out[TTS_KEY_MASK_BYTES]) {
    if (masked_out) masked_out[0] = 0;
    char key[TTS_KEY_BYTES];
    if (!tts_key_sanitize(raw, raw_len, key)) return false;
    size_t n = strlen(key);
    bool saved = false;
    FILE *f = fopen(TTS_KEY_TMP_PATH, "wb");
    if (f) {
        bool wrote = fwrite(key, 1, n, f) == n && fputc('\n', f) == '\n' && fflush(f) == 0;
        int fd = fileno(f);
        if (wrote && fd >= 0) wrote = fsync(fd) == 0;
        if (fclose(f) != 0) wrote = false;
        if (wrote) {
            if (rename(TTS_KEY_TMP_PATH, TTS_KEY_FILE_PATH) == 0) {
                saved = true;
            } else {
                // FatFs 目标文件已存在时 rename 会失败，先删旧文件再改名。
                // FatFs rejects rename over an existing destination; unlink before retrying.
                (void)unlink(TTS_KEY_FILE_PATH);
                saved = rename(TTS_KEY_TMP_PATH, TTS_KEY_FILE_PATH) == 0;
            }
        }
        if (!saved) (void)unlink(TTS_KEY_TMP_PATH);
    }
    if (saved && masked_out) (void)tts_key_mask(key, masked_out);
    tts_clear_key(key);
    return saved;
}

bool tts_key_delete(void) {
    return unlink(TTS_KEY_FILE_PATH) == 0 || errno == ENOENT;
}

typedef struct {
    tts_clip_t *out;
    char *line;
    size_t used;
    tts_decoder_t decoder;
    size_t emitted;
    bool sse, invalid, done, stop;
} stream_t;

static esp_err_t response_header(esp_http_client_event_t *event) {
    if (event->event_id != HTTP_EVENT_ON_HEADER || !event->header_key || !event->header_value) return ESP_OK;
    stream_t *s = event->user_data;
    const char *v = event->header_value;
    if (!strcasecmp(event->header_key,"Content-Type")) {
        s->invalid |= s->sse;
        s->sse = !strncasecmp(v,"text/event-stream",17) && (!v[17] || v[17]==';' || v[17]==' ');
        s->invalid |= !s->sse;
    } else if (!strcasecmp(event->header_key,"Content-Encoding")) {
        s->invalid |= strcasecmp(v,"identity")!=0;
    }
    return ESP_OK;
}

// 每条 SSE 消息独立填充，不能拼接 Base64 字符串。/ Decode each padded SSE audio field separately.
static int digit(unsigned char c) {
    if (c>='A' && c<='Z') return c-'A';
    if (c>='a' && c<='z') return c-'a'+26;
    if (c>='0' && c<='9') return c-'0'+52;
    return c=='+' ? 62 : c=='/' ? 63 : -1;
}
static bool append_audio(tts_clip_t *out,const char *p) {
    size_t len=strlen(p);
    if (len%4) return false;
    for (;len;len-=4,p+=4) {
        int a=digit(p[0]), b=digit(p[1]), c=digit(p[2]), d=digit(p[3]);
        bool pad2=len==4 && p[2]=='=', pad1=len==4 && p[3]=='=';
        if (a<0 || b<0 || (pad2 && !pad1) || (!pad2 && c<0) || (!pad1 && d<0)) return false;
        if (out->capacity-out->size < (size_t)(3-pad2-pad1)) return false;
        out->data[out->size++]=(uint8_t)((a<<2)|(b>>4));
        if (!pad2) out->data[out->size++]=(uint8_t)((b<<4)|(c>>2));
        if (!pad1) out->data[out->size++]=(uint8_t)((c<<6)|d);
    }
    return true;
}

// 帧边界与 SSE/Base64 边界无关。在下一条消息前保留一帧以内的尾部。
// Preserve incomplete PCM frames across independent SSE/Base64 messages.
static bool emit_audio(stream_t *s,bool last) {
    tts_clip_t *out=s->out;
    if (!out->sink) return true;
    size_t n=last ? out->size : out->size-out->size%(2*TTS_FRAME);
    if (!n) return true;
    if (!tts_decode_part(&s->decoder,out->data,n,out->sink,out->context)) return false;
    s->emitted+=n;
    out->size-=n;
    if (out->size) memmove(out->data,out->data+n,out->size);
    return true;
}

static bool consume_line(stream_t *s) {
    if (s->used && s->line[s->used-1]=='\r') --s->used;
    s->line[s->used]=0;
    s->used=0;
    if (!*s->line || *s->line==':') return true;
    if (strncmp(s->line,"data:",5)) return !strncmp(s->line,"event:",6);
    const char *p=s->line+5;
    while (*p==' ') ++p;
    if (!strcmp(p,"[DONE]")) { s->done=true; return true; }
    cJSON *root=cJSON_ParseWithOpts(p,NULL,true);
    if (!root) return false;
    const cJSON *choices=cJSON_GetObjectItemCaseSensitive(root,"choices");
    const cJSON *choice=cJSON_GetArrayItem(choices,0);
    const cJSON *delta=cJSON_GetObjectItemCaseSensitive(choice,"delta");
    const cJSON *audio=cJSON_GetObjectItemCaseSensitive(delta,"audio");
    const cJSON *data=cJSON_GetObjectItemCaseSensitive(audio,"data");
    const cJSON *finish=cJSON_GetObjectItemCaseSensitive(choice,"finish_reason");
    bool ok=cJSON_IsArray(choices) && !cJSON_GetObjectItemCaseSensitive(root,"error");
    if (data && !cJSON_IsNull(data))
        ok=ok && !s->stop && cJSON_IsString(data) && append_audio(s->out,data->valuestring);
    if (finish && !cJSON_IsNull(finish)) {
        ok=ok && cJSON_IsString(finish) && !strcmp(finish->valuestring,"stop");
        s->stop=ok;
    }
    cJSON_Delete(root);
    return ok && emit_audio(s,false);
}

static tts_fetch_result_t read_stream(esp_http_client_handle_t c,stream_t *s,int64_t deadline,
                                      bool (*cancelled)(void)) {
    tts_stream_buffer_t *buf=s->out->stream;
    s->line=(char *)buf->workspace+TTS_CARRY_BYTES;
    size_t budget=(s->out->sink ? 64u*48000u : s->out->capacity)*2+TTS_LINE_BYTES;
    int64_t idle=esp_timer_get_time()+MAX_IDLE_US;
    while (!cancelled() && !s->done) {
        int64_t now=esp_timer_get_time();
        if (now>=deadline || now>=idle) return TTS_FETCH_TIMEOUT;
        int n=esp_http_client_read(c,buf->rx,sizeof(buf->rx));
        if (cancelled()) return TTS_FETCH_FAILED;
        now=esp_timer_get_time();
        if (now>=deadline || now>=idle) return TTS_FETCH_TIMEOUT;
        // 只等当前响应，不重复提交书页。/ Wait for the same response without replaying a POST.
        if (n==-ESP_ERR_HTTP_EAGAIN) continue;
        if (n<=0 || (size_t)n>sizeof(buf->rx) || (size_t)n>budget) return TTS_FETCH_FAILED;
        idle=now+MAX_IDLE_US;
        budget-=(size_t)n;
        for (int i=0; i<n && !s->done; ++i) {
            if (buf->rx[i]=='\n') {
                if (!consume_line(s)) return TTS_FETCH_FAILED;
            } else {
                if (!buf->rx[i] || s->used>=TTS_LINE_BYTES-1) return TTS_FETCH_FAILED;
                s->line[s->used++]=buf->rx[i];
            }
        }
    }
    return !cancelled() && s->done && s->stop && emit_audio(s,true) && tts_sample_count(s->emitted+s->out->size)>0 ?
           TTS_FETCH_OK : TTS_FETCH_FAILED;
}

tts_fetch_result_t tts_fetch(const char *key,unsigned voice,const char *text,size_t length,
                             tts_clip_t *out,bool (*cancelled)(void)) {
    if (!out) return TTS_FETCH_FAILED;
    out->size=0;
    if (!out->stream || !out->data || !out->capacity || !key || !*key || !text || !length || length>MAX_TEXT ||
        memchr(text,0,length) || voice>=tts_voice_count() || cancelled()) return TTS_FETCH_FAILED;
    if (out->data==out->stream->workspace && (!out->sink || out->capacity>sizeof(out->stream->workspace)))
        return TTS_FETCH_FAILED;
    char phrase[MAX_TEXT+1];
    memcpy(phrase,text,length);
    phrase[length]=0;
    cJSON *str=cJSON_CreateString(phrase);
    char *quoted=str ? cJSON_PrintUnformatted(str) : NULL;
    cJSON_Delete(str);
    if (!quoted) return TTS_FETCH_FAILED;
    char body[MAX_TEXT*6+256];
    const char *id=voice==tts_voice_count()-1 ? "mimo_default" : names[voice];
    int len=snprintf(body,sizeof(body),
        "{\"model\":\"mimo-v2.5-tts\",\"messages\":[{\"role\":\"assistant\",\"content\":%s}],"
        "\"audio\":{\"format\":\"pcm16\",\"voice\":\"%s\"},\"stream\":true}",quoted,id);
    cJSON_free(quoted);
    if (len<=0 || (size_t)len>=sizeof(body)) return TTS_FETCH_FAILED;
    stream_t stream={.out=out};
    const esp_http_client_config_t cfg={
        .url="https://api.xiaomimimo.com/v1/chat/completions",.method=HTTP_METHOD_POST,
        .crt_bundle_attach=esp_crt_bundle_attach,.event_handler=response_header,
        .user_data=&stream,.disable_auto_redirect=true,.timeout_ms=CONNECT_MS,
#if defined(CONFIG_MBEDTLS_DYNAMIC_BUFFER) && CONFIG_MBEDTLS_DYNAMIC_BUFFER
        // 与 OTA 一样，握手后在整个流期间保留完整的 TLS 接收区。/ Keep one full TLS RX buffer like OTA.
        .tls_dyn_buf_strategy=HTTP_TLS_DYN_BUF_RX_STATIC,
#endif
        .buffer_size=sizeof(out->stream->rx),.buffer_size_tx=1536,.user_agent="mogo",
    };
    network_http_session_t session={0};
    esp_err_t err;
    esp_http_client_handle_t c=network_http_client_init(&cfg,NETWORK_BEARER_WIFI,&session,&err);
    if (!c) return TTS_FETCH_FAILED;
    int64_t deadline=esp_timer_get_time()+95000000;
    tts_fetch_result_t result=TTS_FETCH_FAILED;
    int status=0;
    if (esp_http_client_set_header(c,"api-key",key)!=ESP_OK ||
        esp_http_client_set_header(c,"Content-Type","application/json")!=ESP_OK ||
        esp_http_client_set_header(c,"Accept-Encoding","identity")!=ESP_OK || cancelled()) goto done;
    err=esp_http_client_open(c,len);
    if (err!=ESP_OK || cancelled()) goto done;
    if (esp_http_client_write(c,body,len)!=len || cancelled()) goto done;
    int64_t size=esp_http_client_fetch_headers(c);
    status=esp_http_client_get_status_code(c);
    if (status==401 || status==403) result=TTS_FETCH_KEY;
    else if (status==402 || status==429) result=TTS_FETCH_LIMIT;
    else if (size==-ESP_ERR_HTTP_EAGAIN || status==408 || status==504) result=TTS_FETCH_TIMEOUT;
    else if (status==200 && size>=0 && stream.sse && !stream.invalid &&
             esp_http_client_set_timeout_ms(c,READ_MS)==ESP_OK)
        result=read_stream(c,&stream,deadline,cancelled);
done:
    esp_http_client_cleanup(c);
    if (result!=TTS_FETCH_OK) out->size=0;
    return result;
}
