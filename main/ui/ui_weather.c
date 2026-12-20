/*
 * 中文：已确认的全宽版画天气组件，纯绘制；优先合成 TF 卡缓存的 684×472 4bpp 精印背景与柔和文字护边，
 * 无卡或未下载时自动回退内置 22.7 KiB 1bpp 兜底图。
 * English: Approved full-width weather widget, paint only; composites TF-cached 684x472 4bpp artwork with
 * soft foreground halos and automatically falls back to built-in 22.7 KiB 1bpp masks when unavailable.
 */
#include "../ui/ui_locale.h"
#include "ui_weather.h"
#include "ui_home_grid.h"
#include "ui_kit.h"
#include "ui_home_card.h"
#include "ui_image_dither.h"
#include "esp_heap_caps.h"
#include "zlib.h"
#ifdef ESP_PLATFORM
#include "image_decode.h"
#include "weather_bg_service.h"
#endif
#include <math.h>
#include <stdio.h>
#include <string.h>

#define WEATHER_WIDTH 612
#define WEATHER_HEIGHT 448
#define WEATHER_REGION_WIDTH 684
#define WEATHER_REGION_HEIGHT 472
#define WEATHER_BACKGROUND_INK 0x50
#define WEATHER_BACKGROUND_ROW_BYTES ((WEATHER_WIDTH+7)/8)
#define WEATHER_4BPP_COL_BYTES (WEATHER_REGION_HEIGHT / 2)
#define WEATHER_4BPP_BYTES (WEATHER_REGION_WIDTH * WEATHER_4BPP_COL_BYTES)
#define WEATHER_BG_CACHE_SLOTS 2u

extern const uint8_t weather_backgrounds_packed[] asm("_binary_weather_backgrounds_wbr_start");
extern const uint8_t weather_backgrounds_end[] asm("_binary_weather_backgrounds_wbr_end");

typedef struct {
    weather_scene_t scene;
    uint32_t generation;
    uint8_t *pixels;
} weather_bg_slot_t;

typedef struct {
    uint8_t v1[4][WEATHER_REGION_HEIGHT];
    uint8_t guard[8][WEATHER_REGION_HEIGHT];
    uint8_t d2v[4][WEATHER_REGION_HEIGHT];
    uint8_t b1v[4][WEATHER_REGION_HEIGHT];
    uint8_t b2v[4][WEATHER_REGION_HEIGHT];
    uint8_t v1_nz[4];
    uint8_t guard_nz[8];
    uint8_t d2v_nz[4];
    uint8_t b1v_nz[4];
    uint8_t b2v_nz[4];
} weather_halo_ring_t;

static const uint8_t k_weather_zero_col[WEATHER_REGION_HEIGHT] = {0};

static uint8_t *s_scratch;
static weather_bg_slot_t s_bg_slots[WEATHER_BG_CACHE_SLOTS];
static weather_halo_ring_t *s_halo_ring;
static uint32_t s_last_poll_gen;
static weather_scene_t s_last_today_scene;
static weather_scene_t s_last_tomorrow_scene;

bool ui_weather_prepare(void) {
    if (!s_scratch) s_scratch = heap_caps_malloc(WEATHER_REGION_WIDTH * WEATHER_REGION_HEIGHT / 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return s_scratch != NULL;
}

void ui_weather_release_backgrounds(void) {
    for (unsigned i = 0; i < WEATHER_BG_CACHE_SLOTS; ++i) {
        heap_caps_free(s_bg_slots[i].pixels);
        s_bg_slots[i].pixels = NULL;
        s_bg_slots[i].scene = WEATHER_SCENE_NEUTRAL;
        s_bg_slots[i].generation = 0;
    }
    heap_caps_free(s_halo_ring);
    s_halo_ring = NULL;
    s_last_poll_gen = 0;
    s_last_today_scene = WEATHER_SCENE_NEUTRAL;
    s_last_tomorrow_scene = WEATHER_SCENE_NEUTRAL;
}

void ui_weather_release(void) {
    // 仅释放 1bpp 兜底暂存；已解码的 4bpp 天气背景像主题背景一样跨页常驻 PSRAM，避免切回首页重复解 PNG。
    // Release only the 1bpp fallback scratch; keep decoded 4bpp backgrounds warm across page switches like header bg.
    heap_caps_free(s_scratch);
    s_scratch = NULL;
}

static bool ensure_halo_ring(void) {
    if (!s_halo_ring) {
        s_halo_ring = heap_caps_malloc(sizeof(*s_halo_ring), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    return s_halo_ring != NULL;
}

static void pack_gray8_to_4bpp(const uint8_t *gray, uint8_t *packed) {
    // 按列优先打包（每列 236 字节，低半字节 y=2k、高半字节 y=2k+1），与竖屏 EPD 物理行排布完全一致。
    // Pack column-major (236 B/col, low nibble y=2k, high nibble y=2k+1) to match portrait EPD physical row layout.
    for (int tx = 0; tx < WEATHER_REGION_WIDTH; tx += 16) {
        int x_end = tx + 16 < WEATHER_REGION_WIDTH ? tx + 16 : WEATHER_REGION_WIDTH;
        for (int y = 0; y < WEATHER_REGION_HEIGHT; y += 2) {
            const uint8_t *src0 = gray + (size_t)y * WEATHER_REGION_WIDTH;
            const uint8_t *src1 = src0 + WEATHER_REGION_WIDTH;
            const size_t k = (size_t)(y >> 1);
            for (int x = tx; x < x_end; ++x) {
                uint8_t lo = (uint8_t)(ui_image_dither_gray(ui_image_wallpaper_tone(src0[x]), x, y) >> 4);
                uint8_t hi = (uint8_t)(ui_image_dither_gray(ui_image_wallpaper_tone(src1[x]), x, y + 1) >> 4);
                packed[(size_t)x * WEATHER_4BPP_COL_BYTES + k] = (uint8_t)(lo | (hi << 4));
            }
        }
    }
}

static const uint8_t *find_cached_scene(weather_scene_t scene) {
    if (scene < WEATHER_SCENE_SUN || scene >= WEATHER_SCENE_COUNT || !s_halo_ring) return NULL;
    for (unsigned i = 0; i < WEATHER_BG_CACHE_SLOTS; ++i) {
        if (s_bg_slots[i].pixels && s_bg_slots[i].scene == scene) return s_bg_slots[i].pixels;
    }
    return NULL;
}

static weather_bg_slot_t *acquire_bg_slot(weather_scene_t scene, weather_scene_t keep_other) {
    for (unsigned i = 0; i < WEATHER_BG_CACHE_SLOTS; ++i) {
        if (s_bg_slots[i].scene == scene && s_bg_slots[i].pixels) return &s_bg_slots[i];
    }
    for (unsigned i = 0; i < WEATHER_BG_CACHE_SLOTS; ++i) {
        if (!s_bg_slots[i].pixels) {
            s_bg_slots[i].pixels = heap_caps_malloc(WEATHER_4BPP_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!s_bg_slots[i].pixels) return NULL;
            return &s_bg_slots[i];
        }
    }
    for (unsigned i = 0; i < WEATHER_BG_CACHE_SLOTS; ++i) {
        if (s_bg_slots[i].scene != keep_other) return &s_bg_slots[i];
    }
    return &s_bg_slots[0];
}

bool ui_weather_set_scene_gray8(weather_scene_t scene, const uint8_t *gray, int width, int height) {
    if (!gray || width != WEATHER_REGION_WIDTH || height != WEATHER_REGION_HEIGHT ||
        scene < WEATHER_SCENE_SUN || scene >= WEATHER_SCENE_COUNT) {
        return false;
    }
    if (!ensure_halo_ring()) return false;
    weather_bg_slot_t *slot = acquire_bg_slot(scene, WEATHER_SCENE_NEUTRAL);
    if (!slot) return false;
    pack_gray8_to_4bpp(gray, slot->pixels);
    slot->scene = scene;
    slot->generation = 1u;
    return true;
}

#ifdef ESP_PLATFORM
static void sync_one_scene(weather_scene_t scene, weather_scene_t keep_other, uint32_t gen) {
    if (scene < WEATHER_SCENE_SUN || scene >= WEATHER_SCENE_COUNT) return;
    for (unsigned i = 0; i < WEATHER_BG_CACHE_SLOTS; ++i) {
        if (s_bg_slots[i].pixels && s_bg_slots[i].scene == scene && s_bg_slots[i].generation == gen) {
            return;
        }
    }
    char path[128];
    if (!weather_bg_resolve_scene_path(scene, path, sizeof(path))) {
        for (unsigned i = 0; i < WEATHER_BG_CACHE_SLOTS; ++i) {
            if (s_bg_slots[i].scene == scene) {
                heap_caps_free(s_bg_slots[i].pixels);
                s_bg_slots[i].pixels = NULL;
                s_bg_slots[i].scene = WEATHER_SCENE_NEUTRAL;
                s_bg_slots[i].generation = 0;
            }
        }
        return;
    }
    uint8_t *gray = heap_caps_malloc((size_t)WEATHER_REGION_WIDTH * WEATHER_REGION_HEIGHT,
                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!gray) return;
    bool decoded = book_image_file_grayscale(path, true, WEATHER_REGION_WIDTH, WEATHER_REGION_HEIGHT, gray);
    if (decoded && ensure_halo_ring()) {
        weather_bg_slot_t *slot = acquire_bg_slot(scene, keep_other);
        if (slot) {
            pack_gray8_to_4bpp(gray, slot->pixels);
            slot->scene = scene;
            slot->generation = gen;
        }
    }
    heap_caps_free(gray);
}
#endif

static void active_scenes_for(const app_weather_view_t *view, int64_t now,
                              weather_scene_t *today_out, weather_scene_t *tomorrow_out) {
    *today_out = WEATHER_SCENE_NEUTRAL;
    *tomorrow_out = WEATHER_SCENE_NEUTRAL;
    if (!view || !view->has_forecast) return;
    const weather_day_t *d0 = weather_day_for(&view->forecast, now, false);
    const weather_day_t *d1 = weather_day_for(&view->forecast, now, true);
    if (d0) *today_out = weather_scene(d0->code);
    if (d1) *tomorrow_out = weather_scene(d1->code);
}

#ifdef ESP_PLATFORM
static void evict_stale_slots(weather_scene_t s0, weather_scene_t s1, uint32_t gen) {
    for (unsigned i = 0; i < WEATHER_BG_CACHE_SLOTS; ++i) {
        if (!s_bg_slots[i].pixels) continue;
        bool needed = (s_bg_slots[i].scene == s0 || s_bg_slots[i].scene == s1);
        if (!needed || s_bg_slots[i].generation != gen) {
            heap_caps_free(s_bg_slots[i].pixels);
            s_bg_slots[i].pixels = NULL;
            s_bg_slots[i].scene = WEATHER_SCENE_NEUTRAL;
            s_bg_slots[i].generation = 0;
        }
    }
}

static void release_ring_if_empty(void) {
    for (unsigned i = 0; i < WEATHER_BG_CACHE_SLOTS; ++i) {
        if (s_bg_slots[i].pixels) return;
    }
    heap_caps_free(s_halo_ring);
    s_halo_ring = NULL;
}
#endif

void ui_weather_sync(const app_weather_view_t *view, int64_t now) {
    weather_scene_t s0, s1;
    active_scenes_for(view, now, &s0, &s1);
    s_last_today_scene = s0;
    s_last_tomorrow_scene = s1;
#ifdef ESP_PLATFORM
    uint32_t gen = weather_bg_asset_generation();
    s_last_poll_gen = gen;
    if (s0 < WEATHER_SCENE_SUN && s1 < WEATHER_SCENE_SUN) {
        ui_weather_release_backgrounds();
        s_last_poll_gen = gen;
        return;
    }
    // 仅同步进页即见的今日背景；明日背景由空闲预热或点击切换时按需解码，不拖慢首页切页。
    // Sync only today's immediately visible scene here; tomorrow loads lazily on idle prefetch or tab tap.
    evict_stale_slots(s0, s1, gen);
    sync_one_scene(s0, s1, gen);
    release_ring_if_empty();
#else
    (void)s0;
    (void)s1;
#endif
}

void ui_weather_ensure_day(const app_weather_view_t *view, int64_t now, bool tomorrow) {
    weather_scene_t s0, s1;
    active_scenes_for(view, now, &s0, &s1);
    s_last_today_scene = s0;
    s_last_tomorrow_scene = s1;
#ifdef ESP_PLATFORM
    uint32_t gen = weather_bg_asset_generation();
    s_last_poll_gen = gen;
    weather_scene_t target = tomorrow ? s1 : s0;
    weather_scene_t keep = tomorrow ? s0 : s1;
    if (target < WEATHER_SCENE_SUN) return;
    evict_stale_slots(s0, s1, gen);
    sync_one_scene(target, keep, gen);
    release_ring_if_empty();
#else
    (void)tomorrow;
    (void)s0;
    (void)s1;
#endif
}

void ui_weather_prefetch(const app_weather_view_t *view, int64_t now) {
#ifdef ESP_PLATFORM
    weather_scene_t s0, s1;
    active_scenes_for(view, now, &s0, &s1);
    if (s1 < WEATHER_SCENE_SUN || s1 == s0) return;
    uint32_t gen = weather_bg_asset_generation();
    for (unsigned i = 0; i < WEATHER_BG_CACHE_SLOTS; ++i) {
        if (s_bg_slots[i].pixels && s_bg_slots[i].scene == s1 && s_bg_slots[i].generation == gen) {
            return;
        }
    }
    sync_one_scene(s1, s0, gen);
#else
    (void)view;
    (void)now;
#endif
}

bool ui_weather_poll(const app_weather_view_t *view, int64_t now) {
#ifdef ESP_PLATFORM
    weather_scene_t s0, s1;
    active_scenes_for(view, now, &s0, &s1);
    uint32_t gen = weather_bg_asset_generation();
    if (gen == s_last_poll_gen && s0 == s_last_today_scene && s1 == s_last_tomorrow_scene) {
        return false;
    }
    bool had_bg = find_cached_scene(s0) != NULL || find_cached_scene(s1) != NULL;
    uint32_t prev_gen = s_last_poll_gen;
    ui_weather_sync(view, now);
    bool has_bg = find_cached_scene(s0) != NULL || find_cached_scene(s1) != NULL;
    return had_bg || has_bg || (prev_gen != gen && (s0 >= WEATHER_SCENE_SUN || s1 >= WEATHER_SCENE_SUN));
#else
    (void)view;
    (void)now;
    return false;
#endif
}

static void text(uint8_t *f,int x,int y,int px,const char *s,int align,int ink,int bg) {
    ui_text_fixed_context_aa_vc(f,x,y,px,s,s,align,ink<<4,bg<<4);
}
static void tx(uint8_t *f,int x,int y,int px,const char *s){text(f,x,y,px,s,EPD_DRAW_ALIGN_LEFT,0,15);}
static void tc(uint8_t *f,int x,int y,int px,const char *s){text(f,x,y,px,s,EPD_DRAW_ALIGN_CENTER,0,15);}
static void stroke(uint8_t *f,double ax,double ay,double bx,double by,int width,int gray) {
    int n=(int)ceil(hypot(bx-ax,by-ay)*2);
    for(int i=0;i<=n;i++){
        double t=n?(double)i/n:0;
        epd_fill_circle((int)round(ax+(bx-ax)*t),(int)round(ay+(by-ay)*t),width/2,gray,f);
    }
}
static uint32_t background_word(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static voidpf weather_zalloc(voidpf opaque, uInt items, uInt bytes) {
    (void)opaque;
    return heap_caps_calloc(items, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
}
static void weather_zfree(voidpf opaque, voidpf memory) {
    (void)opaque;
    heap_caps_free(memory);
}
static bool background_scene(const uint8_t *data,size_t size,weather_scene_t scene,
                             const uint8_t **cursor,const uint8_t **end) {
    const unsigned header_size=12+WEATHER_SCENE_COUNT*4;
    const uint8_t header[]={ 'W','B','Z','1',WEATHER_WIDTH&255,WEATHER_WIDTH>>8,
        WEATHER_HEIGHT&255,WEATHER_HEIGHT>>8,WEATHER_SCENE_COUNT-1,0,WEATHER_BACKGROUND_ROW_BYTES,0 };
    if(!data||size<header_size||scene<WEATHER_SCENE_SUN||scene>=WEATHER_SCENE_COUNT||
       memcmp(data,header,sizeof(header)))return false;
    unsigned index=(unsigned)(scene-WEATHER_SCENE_SUN);
    uint32_t start=background_word(data+12+index*4),stop=background_word(data+16+index*4);
    if(start<header_size||start>=stop||stop>size)return false;
    *cursor=data+start;*end=data+stop;
    return true;
}
typedef struct {
    z_stream stream;
    bool open;
    bool finished;
} weather_bg_reader_t;
static bool background_open(weather_bg_reader_t *reader,const uint8_t *cursor,const uint8_t *end) {
    memset(reader,0,sizeof(*reader));
    if(!cursor||!end||end<=cursor)return false;
    reader->stream.zalloc=weather_zalloc;
    reader->stream.zfree=weather_zfree;
    reader->stream.next_in=(Bytef *)cursor;
    reader->stream.avail_in=(uInt)(end-cursor);
    if(inflateInit(&reader->stream)!=Z_OK)return false;
    reader->open=true;
    return true;
}
static void background_close(weather_bg_reader_t *reader) {
    if(reader&&reader->open){inflateEnd(&reader->stream);reader->open=false;}
}
static bool background_row(weather_bg_reader_t *reader,uint8_t *row) {
    if(!reader||!reader->open||reader->finished)return false;
    reader->stream.next_out=row;
    reader->stream.avail_out=WEATHER_BACKGROUND_ROW_BYTES;
    int status=inflate(&reader->stream,Z_NO_FLUSH);
    if((status!=Z_OK&&status!=Z_STREAM_END)||reader->stream.avail_out)return false;
    if(status==Z_STREAM_END)reader->finished=true;
    return true;
}
static bool __attribute__((unused)) background_finish(weather_bg_reader_t *reader) {
    if(!reader||!reader->open)return false;
    if(!reader->finished){
        uint8_t extra=0;
        reader->stream.next_out=&extra;
        reader->stream.avail_out=1;
        if(inflate(&reader->stream,Z_FINISH)!=Z_STREAM_END)return false;
        reader->finished=true;
    }
    return reader->stream.total_out==(uLong)(WEATHER_HEIGHT*WEATHER_BACKGROUND_ROW_BYTES)&&
           reader->stream.avail_in==0;
}
static void draw_background(uint8_t *f,EpdRect region,weather_scene_t scene){
    const uint8_t *cursor,*end;
    if(!background_scene(weather_backgrounds_packed,(size_t)(weather_backgrounds_end-weather_backgrounds_packed),
                         scene,&cursor,&end))return;
    weather_bg_reader_t reader;
    if(!background_open(&reader,cursor,end))return;
    // 逐行解压并复用到对应的显示行，临时解压状态放 PSRAM、绘完即释，不增加常驻缓存。
    // Stream one row at a time with temporary PSRAM inflate state freed on exit; no persistent cache.
    uint8_t row[WEATHER_BACKGROUND_ROW_BYTES];
    int source_y=-1;
    for(int y=0;y<region.height;++y){
        int sy=y*WEATHER_HEIGHT/region.height;
        while(source_y<sy){if(!background_row(&reader,row)){background_close(&reader);return;}++source_y;}
        for(int x=0;x<region.width;++x){
            int sx=x*WEATHER_WIDTH/region.width;
            if(row[sx/8]&(1u<<(sx%8)))
                epd_draw_pixel(region.x+x,region.y+y,WEATHER_BACKGROUND_INK,f);
        }
    }
    background_close(&reader);
}

static void solar_event(uint8_t *f,int cx,int cy,bool rising){
    // 日出仅半轮太阳露出地平线；日落用半空的完整太阳与向地面落下的箭头。
    // Sunrise is a half sun at the horizon; sunset is a full airborne sun and a downward ground arrow.
    const double pi=3.141592653589793;
    stroke(f,cx-24,cy+10,cx+24,cy+10,2,0);
    if(rising){
        for(int i=0;i<64;i++){
            double a=pi+i*pi/64,b=pi+(i+1)*pi/64;
            stroke(f,cx+cos(a)*17,cy+10+sin(a)*17,cx+cos(b)*17,cy+10+sin(b)*17,2,0);
        }
    }else{
        for(int i=0;i<96;i++){
            double a=i*2*pi/96,b=(i+1)*2*pi/96;
            stroke(f,cx+cos(a)*8,cy-17+sin(a)*8,cx+cos(b)*8,cy-17+sin(b)*8,2,0);
        }
        stroke(f,cx-13,cy-17,cx-17,cy-17,2,0);
        stroke(f,cx+13,cy-17,cx+17,cy-17,2,0);
        stroke(f,cx,cy-30,cx,cy-34,2,0);
        stroke(f,cx-10,cy-27,cx-13,cy-30,2,0);
        stroke(f,cx+10,cy-27,cx+13,cy-30,2,0);
        stroke(f,cx,cy-3,cx,cy+6,2,0);
        stroke(f,cx,cy+6,cx-4,cy+2,2,0);
        stroke(f,cx,cy+6,cx+4,cy+2,2,0);
    }
}

static void fit_label(char *text_value, int px, int width) {
    while (*text_value && ui_text_fixed_width_px(px, text_value) > width) {
        size_t n = strlen(text_value) - 1;
        while (n && ((unsigned char)text_value[n] & 192) == 128) --n;
        text_value[n] = 0;
    }
}
static uint8_t scratch_pixel(int x, int y) {
    size_t i = (size_t)y * WEATHER_REGION_WIDTH + x;
    return ((i & 1) ? s_scratch[i / 2] >> 4 : s_scratch[i / 2] & 15) << 4;
}
static void clear_foreground_halo(uint8_t *f,EpdRect region){
    // 同一行连续笔画的圆形留白合并为七条横线，避免反复覆盖同一像素。
    // Union the round paper halos of contiguous ink into seven spans instead of repeated pixel writes.
    static const int pads[7]={0,2,2,3,2,2,0};
    for(int y=0;y<region.height;++y)for(int x=0;x<region.width;){
        if(scratch_pixel(x,y)>=224){++x;continue;}
        int start=x;
        do{++x;}while(x<region.width&&scratch_pixel(x,y)<224);
        for(int dy=-3;dy<=3;++dy){
            int yy=y+dy;
            if(yy<0||yy>=region.height)continue;
            int left=start-pads[dy+3],right=x+pads[dy+3];
            if(left<0)left=0;
            if(right>region.width)right=region.width;
            epd_draw_hline(left+region.x,yy+region.y,right-left,255,f);
        }
    }
}

/* ---- 4bpp 背景原位列连续柔和护边合成 / In-Place Column-Contiguous 4bpp Soft-Halo Compositor ---- */

typedef enum {
    WEATHER_FB_GENERIC = 0,
    WEATHER_FB_INV_PORTRAIT_EVEN,
    WEATHER_FB_PORTRAIT_EVEN,
} weather_fb_kind_t;

typedef struct {
    weather_fb_kind_t kind;
    int pw, ph;
    int origin, dx, dy;
    int left, top;
} weather_fb_layout_t;

static weather_fb_layout_t weather_fb_layout_init(EpdRect region) {
    const int pw = epd_width(), ph = epd_height();
    const enum EpdRotation rot = epd_get_rotation();
    weather_fb_layout_t l = {
        .kind = WEATHER_FB_GENERIC,
        .pw = pw,
        .ph = ph,
        .origin = 0,
        .dx = 1,
        .dy = pw,
        .left = region.x,
        .top = region.y,
    };
    switch (rot) {
        case EPD_ROT_INVERTED_PORTRAIT:
            l.origin = pw * (ph - 1);
            l.dx = -pw;
            l.dy = 1;
            if ((pw & 1) == 0 && (region.y & 1) == 0) l.kind = WEATHER_FB_INV_PORTRAIT_EVEN;
            break;
        case EPD_ROT_PORTRAIT:
            l.origin = pw - 1;
            l.dx = pw;
            l.dy = -1;
            if ((pw & 1) == 0 && (region.y & 1) == 0) l.kind = WEATHER_FB_PORTRAIT_EVEN;
            break;
        case EPD_ROT_INVERTED_LANDSCAPE:
            l.origin = pw * ph - 1;
            l.dx = -1;
            l.dy = -pw;
            break;
        case EPD_ROT_LANDSCAPE:
        default:
            break;
    }
    return l;
}

static void weather_fill_rect_fast(uint8_t *f, EpdRect r, uint8_t gray) {
    const int pw = epd_width(), ph = epd_height();
    const enum EpdRotation rot = epd_get_rotation();
    if ((pw & 1) == 0 && (r.y & 1) == 0 && (r.height & 1) == 0 &&
        r.width > 0 && r.height > 0 &&
        (rot == EPD_ROT_INVERTED_PORTRAIT || rot == EPD_ROT_PORTRAIT)) {
        const uint8_t fill = (uint8_t)((gray & 0xF0u) | (gray >> 4));
        const size_t row_stride = (size_t)(pw >> 1);
        const size_t bytes = (size_t)(r.height >> 1);
        if (rot == EPD_ROT_INVERTED_PORTRAIT) {
            const size_t col_off = (size_t)(r.y >> 1);
            for (int x = r.x; x < r.x + r.width; ++x) {
                memset(f + (size_t)(ph - 1 - x) * row_stride + col_off, fill, bytes);
            }
            return;
        }
        const size_t col_off = (size_t)((pw - r.y - r.height) >> 1);
        for (int x = r.x; x < r.x + r.width; ++x) {
            memset(f + (size_t)x * row_stride + col_off, fill, bytes);
        }
        return;
    }
    epd_fill_rect(r, gray, f);
}

typedef struct {
    weather_halo_ring_t *ring;
    const uint8_t *fb;
    weather_fb_layout_t layout;
    int next_v1;
    int next_d2v;
    int next_b1v;
    int next_b2v;
} weather_halo_pipe_t;

static void halo_stage_v1(weather_halo_pipe_t *p, int col) {
    const unsigned slot = (unsigned)col & 3u;
    if (col < 0 || col >= WEATHER_REGION_WIDTH) {
        p->ring->v1_nz[slot] = 0u;
        return;
    }
    uint8_t raw[WEATHER_REGION_HEIGHT];
    const weather_fb_layout_t *l = &p->layout;
    if (l->kind == WEATHER_FB_INV_PORTRAIT_EVEN) {
        const size_t py = (size_t)(l->ph - 1 - (l->left + col));
        const uint8_t *fb_col = p->fb + py * (size_t)(l->pw >> 1) + (size_t)(l->top >> 1);
        uint8_t acc = 0xFFu;
        for (int k = 0; k < WEATHER_4BPP_COL_BYTES; ++k) acc &= fb_col[k];
        if (acc == 0xFFu) {
            p->ring->v1_nz[slot] = 0u;
            return;
        }
        for (int k = 0; k < WEATHER_4BPP_COL_BYTES; ++k) {
            uint8_t b = fb_col[k];
            if (b == 0xFFu) {
                raw[k * 2] = 0u;
                raw[k * 2 + 1] = 0u;
            } else {
                raw[k * 2] = (b & 0x0Fu) != 0x0Fu ? 255u : 0u;
                raw[k * 2 + 1] = (b & 0xF0u) != 0xF0u ? 255u : 0u;
            }
        }
    } else if (l->kind == WEATHER_FB_PORTRAIT_EVEN) {
        const size_t py = (size_t)(l->left + col);
        const uint8_t *fb_end = p->fb + py * (size_t)(l->pw >> 1) + (size_t)((l->pw - 2 - l->top) >> 1);
        uint8_t acc = 0xFFu;
        for (int k = 0; k < WEATHER_4BPP_COL_BYTES; ++k) acc &= fb_end[-k];
        if (acc == 0xFFu) {
            p->ring->v1_nz[slot] = 0u;
            return;
        }
        for (int k = 0; k < WEATHER_4BPP_COL_BYTES; ++k) {
            uint8_t b = fb_end[-k];
            if (b == 0xFFu) {
                raw[k * 2] = 0u;
                raw[k * 2 + 1] = 0u;
            } else {
                raw[k * 2] = (b & 0xF0u) != 0xF0u ? 255u : 0u;
                raw[k * 2 + 1] = (b & 0x0Fu) != 0x0Fu ? 255u : 0u;
            }
        }
    } else {
        int pixel = l->origin + (l->left + col) * l->dx + l->top * l->dy;
        bool any = false;
        for (int y = 0; y < WEATHER_REGION_HEIGHT; ++y, pixel += l->dy) {
            unsigned shift = ((unsigned)pixel & 1u) * 4u;
            uint8_t nib = (uint8_t)((p->fb[pixel >> 1] >> shift) & 15u);
            if (nib != 15u) {
                raw[y] = 255u;
                any = true;
            } else {
                raw[y] = 0u;
            }
        }
        if (!any) {
            p->ring->v1_nz[slot] = 0u;
            return;
        }
    }
    uint8_t *dst = p->ring->v1[slot];
    dst[0] = raw[0] | raw[1];
    for (int y = 1; y < WEATHER_REGION_HEIGHT - 1; ++y) {
        dst[y] = raw[y - 1] | raw[y] | raw[y + 1];
    }
    dst[WEATHER_REGION_HEIGHT - 1] = raw[WEATHER_REGION_HEIGHT - 2] | raw[WEATHER_REGION_HEIGHT - 1];
    p->ring->v1_nz[slot] = 1u;
}

static void halo_ensure_v1(weather_halo_pipe_t *p, int target) {
    while (p->next_v1 <= target) halo_stage_v1(p, p->next_v1++);
}

static void halo_stage_guard_d2v(weather_halo_pipe_t *p, int col) {
    const unsigned gslot = (unsigned)col & 7u;
    const unsigned dslot = (unsigned)col & 3u;
    const unsigned i0 = (unsigned)(col - 1) & 3u;
    const unsigned i1 = (unsigned)col & 3u;
    const unsigned i2 = (unsigned)(col + 1) & 3u;
    if (!p->ring->v1_nz[i0] && !p->ring->v1_nz[i1] && !p->ring->v1_nz[i2]) {
        p->ring->guard_nz[gslot] = 0u;
        p->ring->d2v_nz[dslot] = 0u;
        return;
    }
    const uint8_t *a = p->ring->v1_nz[i0] ? p->ring->v1[i0] : k_weather_zero_col;
    const uint8_t *b = p->ring->v1_nz[i1] ? p->ring->v1[i1] : k_weather_zero_col;
    const uint8_t *c = p->ring->v1_nz[i2] ? p->ring->v1[i2] : k_weather_zero_col;
    uint8_t *guard = p->ring->guard[gslot];
    uint8_t *d2v = p->ring->d2v[dslot];
    for (int y = 0; y < WEATHER_REGION_HEIGHT; ++y) guard[y] = a[y] | b[y] | c[y];
    d2v[0] = guard[0] | guard[1];
    for (int y = 1; y < WEATHER_REGION_HEIGHT - 1; ++y) d2v[y] = guard[y - 1] | guard[y] | guard[y + 1];
    d2v[WEATHER_REGION_HEIGHT - 1] = guard[WEATHER_REGION_HEIGHT - 2] | guard[WEATHER_REGION_HEIGHT - 1];
    p->ring->guard_nz[gslot] = 1u;
    p->ring->d2v_nz[dslot] = 1u;
}

static void halo_ensure_d2v(weather_halo_pipe_t *p, int target) {
    while (p->next_d2v <= target) {
        int col = p->next_d2v++;
        halo_ensure_v1(p, col + 1);
        halo_stage_guard_d2v(p, col);
    }
}

static void halo_stage_b1v(weather_halo_pipe_t *p, int col) {
    const unsigned slot = (unsigned)col & 3u;
    const unsigned i0 = (unsigned)(col - 1) & 3u;
    const unsigned i1 = (unsigned)col & 3u;
    const unsigned i2 = (unsigned)(col + 1) & 3u;
    if (!p->ring->d2v_nz[i0] && !p->ring->d2v_nz[i1] && !p->ring->d2v_nz[i2]) {
        p->ring->b1v_nz[slot] = 0u;
        return;
    }
    const uint8_t *a = p->ring->d2v_nz[i0] ? p->ring->d2v[i0] : k_weather_zero_col;
    const uint8_t *b = p->ring->d2v_nz[i1] ? p->ring->d2v[i1] : k_weather_zero_col;
    const uint8_t *c = p->ring->d2v_nz[i2] ? p->ring->d2v[i2] : k_weather_zero_col;
    uint8_t d2[WEATHER_REGION_HEIGHT];
    for (int y = 0; y < WEATHER_REGION_HEIGHT; ++y) d2[y] = a[y] | b[y] | c[y];
    uint8_t *dst = p->ring->b1v[slot];
    int sum = d2[0] + d2[1] + d2[2];
    for (int y = 0; y < WEATHER_REGION_HEIGHT; ++y) {
        dst[y] = (uint8_t)((sum + 2) >> 2);
        if (y >= 1) sum -= d2[y - 1];
        if (y + 3 < WEATHER_REGION_HEIGHT) sum += d2[y + 3];
    }
    p->ring->b1v_nz[slot] = 1u;
}

static void halo_ensure_b1v(weather_halo_pipe_t *p, int target) {
    while (p->next_b1v <= target) {
        int col = p->next_b1v++;
        halo_ensure_d2v(p, col + 1);
        halo_stage_b1v(p, col);
    }
}

static void halo_stage_b2v(weather_halo_pipe_t *p, int col) {
    const unsigned slot = (unsigned)col & 3u;
    const unsigned i0 = (unsigned)(col - 1) & 3u;
    const unsigned i1 = (unsigned)col & 3u;
    const unsigned i2 = (unsigned)(col + 1) & 3u;
    const unsigned i3 = (unsigned)(col + 2) & 3u;
    if (!p->ring->b1v_nz[i0] && !p->ring->b1v_nz[i1] &&
        !p->ring->b1v_nz[i2] && !p->ring->b1v_nz[i3]) {
        p->ring->b2v_nz[slot] = 0u;
        return;
    }
    const uint8_t *c0 = p->ring->b1v_nz[i0] ? p->ring->b1v[i0] : k_weather_zero_col;
    const uint8_t *c1 = p->ring->b1v_nz[i1] ? p->ring->b1v[i1] : k_weather_zero_col;
    const uint8_t *c2 = p->ring->b1v_nz[i2] ? p->ring->b1v[i2] : k_weather_zero_col;
    const uint8_t *c3 = p->ring->b1v_nz[i3] ? p->ring->b1v[i3] : k_weather_zero_col;
    uint8_t b1h[WEATHER_REGION_HEIGHT];
    for (int y = 0; y < WEATHER_REGION_HEIGHT; ++y) {
        b1h[y] = (uint8_t)((c0[y] + c1[y] + c2[y] + c3[y] + 2) >> 2);
    }
    uint8_t *dst = p->ring->b2v[slot];
    int sum = b1h[0] + b1h[1];
    for (int y = 0; y < WEATHER_REGION_HEIGHT; ++y) {
        dst[y] = (uint8_t)((sum + 2) >> 2);
        if (y >= 2) sum -= b1h[y - 2];
        if (y + 2 < WEATHER_REGION_HEIGHT) sum += b1h[y + 2];
    }
    p->ring->b2v_nz[slot] = 1u;
}

static void halo_ensure_b2v(weather_halo_pipe_t *p, int target) {
    while (p->next_b2v <= target) {
        int col = p->next_b2v++;
        halo_ensure_b1v(p, col + 2);
        halo_stage_b2v(p, col);
    }
}

static inline uint8_t blend_halo_nib(uint8_t bg_nib, unsigned halo, int x, int y) {
    if (bg_nib >= 15u) return 15u;
    if (halo == 0u) return bg_nib;
    if (halo >= 255u) return 15u;
    static const uint8_t bayer4[4][4] = {
        { 0,  8,  2, 10},
        {12,  4, 14,  6},
        { 3, 11,  1,  9},
        {15,  7, 13,  5},
    };
    unsigned ink = 15u - bg_nib;
    unsigned alpha = 255u - halo;
    unsigned thr = (unsigned)bayer4[y & 3][x & 3] * 16u + 8u;
    unsigned out_ink = (ink * alpha + thr) >> 8;
    if (out_ink > ink) out_ink = ink;
    return (uint8_t)(15u - out_ink);
}

static void composite_4bpp_soft_halo(uint8_t *f, EpdRect region, const uint8_t *bg_packed) {
    // 零分配原位列连续管线（11.1 KiB PSRAM）：沿竖屏物理行连续读写 fb 与列优先 4bpp 背景，
    // 无整数除法、无逐像素坐标变换、空列直接整列拷贝，保留 3x3 贴边白护圈 + 对称柔边。
    // Zero-alloc in-place column-contiguous pipeline (11.1 KiB PSRAM): streams fb and column-major 4bpp
    // background sequentially along portrait scanlines with division-free symmetric halo and fast memcpy columns.
    weather_halo_ring_t *ring = s_halo_ring;
    if (!ring) return;
    weather_halo_pipe_t pipe = {
        .ring = ring,
        .fb = f,
        .layout = weather_fb_layout_init(region),
        .next_v1 = -5,
        .next_d2v = -4,
        .next_b1v = -3,
        .next_b2v = -2,
    };
    const weather_fb_layout_t *l = &pipe.layout;

    for (int x = 0; x < WEATHER_REGION_WIDTH; ++x) {
        halo_ensure_b2v(&pipe, x + 1);
        const uint8_t *bg_col = bg_packed + (size_t)x * WEATHER_4BPP_COL_BYTES;
        const bool in_tabs_x = (x >= 448 && x < 648);
        const unsigned gslot = (unsigned)x & 7u;
        const unsigned h0i = (unsigned)(x - 2) & 3u;
        const unsigned h1i = (unsigned)(x - 1) & 3u;
        const unsigned h2i = (unsigned)x & 3u;
        const unsigned h3i = (unsigned)(x + 1) & 3u;
        const bool has_guard = ring->guard_nz[gslot] != 0u;
        const bool has_halo = (ring->b2v_nz[h0i] | ring->b2v_nz[h1i] | ring->b2v_nz[h2i] | ring->b2v_nz[h3i]) != 0u;

        if (l->kind == WEATHER_FB_INV_PORTRAIT_EVEN) {
            const size_t py = (size_t)(l->ph - 1 - (l->left + x));
            uint8_t *fb_col = f + py * (size_t)(l->pw >> 1) + (size_t)(l->top >> 1);
            if (!has_guard && !has_halo && !in_tabs_x) {
                memcpy(fb_col, bg_col, WEATHER_4BPP_COL_BYTES);
                continue;
            }
            const uint8_t *guard = has_guard ? ring->guard[gslot] : k_weather_zero_col;
            const uint8_t *h0 = ring->b2v_nz[h0i] ? ring->b2v[h0i] : k_weather_zero_col;
            const uint8_t *h1 = ring->b2v_nz[h1i] ? ring->b2v[h1i] : k_weather_zero_col;
            const uint8_t *h2 = ring->b2v_nz[h2i] ? ring->b2v[h2i] : k_weather_zero_col;
            const uint8_t *h3 = ring->b2v_nz[h3i] ? ring->b2v[h3i] : k_weather_zero_col;
            for (int k = 0; k < WEATHER_4BPP_COL_BYTES; ++k) {
                if (in_tabs_x && k >= 10 && k < 32) continue;
                uint8_t bg_b = bg_col[k];
                if (bg_b == 0xFFu) continue;
                int y0 = k * 2;
                int y1 = y0 + 1;
                uint8_t g0 = guard[y0];
                uint8_t g1 = guard[y1];
                if (g0 && g1) continue;
                unsigned halo0 = has_halo ? (unsigned)(h0[y0] + h1[y0] + h2[y0] + h3[y0] + 2) >> 2 : 0u;
                unsigned halo1 = has_halo ? (unsigned)(h0[y1] + h1[y1] + h2[y1] + h3[y1] + 2) >> 2 : 0u;
                if (!g0 && !g1 && halo0 == 0u && halo1 == 0u) {
                    fb_col[k] = bg_b;
                    continue;
                }
                uint8_t fb_b = fb_col[k];
                if (!g0) {
                    uint8_t n0 = blend_halo_nib((uint8_t)(bg_b & 0x0Fu), halo0, x, y0);
                    fb_b = (uint8_t)((fb_b & 0xF0u) | n0);
                }
                if (!g1) {
                    uint8_t n1 = blend_halo_nib((uint8_t)(bg_b >> 4), halo1, x, y1);
                    fb_b = (uint8_t)((fb_b & 0x0Fu) | (n1 << 4));
                }
                fb_col[k] = fb_b;
            }
            continue;
        }

        if (l->kind == WEATHER_FB_PORTRAIT_EVEN) {
            const size_t py = (size_t)(l->left + x);
            uint8_t *fb_end = f + py * (size_t)(l->pw >> 1) + (size_t)((l->pw - 2 - l->top) >> 1);
            if (!has_guard && !has_halo && !in_tabs_x) {
                for (int k = 0; k < WEATHER_4BPP_COL_BYTES; ++k) {
                    uint8_t b = bg_col[k];
                    fb_end[-k] = (uint8_t)((b >> 4) | (b << 4));
                }
                continue;
            }
            const uint8_t *guard = has_guard ? ring->guard[gslot] : k_weather_zero_col;
            const uint8_t *h0 = ring->b2v_nz[h0i] ? ring->b2v[h0i] : k_weather_zero_col;
            const uint8_t *h1 = ring->b2v_nz[h1i] ? ring->b2v[h1i] : k_weather_zero_col;
            const uint8_t *h2 = ring->b2v_nz[h2i] ? ring->b2v[h2i] : k_weather_zero_col;
            const uint8_t *h3 = ring->b2v_nz[h3i] ? ring->b2v[h3i] : k_weather_zero_col;
            for (int k = 0; k < WEATHER_4BPP_COL_BYTES; ++k) {
                if (in_tabs_x && k >= 10 && k < 32) continue;
                uint8_t bg_b = bg_col[k];
                if (bg_b == 0xFFu) continue;
                int y0 = k * 2;
                int y1 = y0 + 1;
                uint8_t g0 = guard[y0];
                uint8_t g1 = guard[y1];
                if (g0 && g1) continue;
                unsigned halo0 = has_halo ? (unsigned)(h0[y0] + h1[y0] + h2[y0] + h3[y0] + 2) >> 2 : 0u;
                unsigned halo1 = has_halo ? (unsigned)(h0[y1] + h1[y1] + h2[y1] + h3[y1] + 2) >> 2 : 0u;
                if (!g0 && !g1 && halo0 == 0u && halo1 == 0u) {
                    fb_end[-k] = (uint8_t)((bg_b >> 4) | (bg_b << 4));
                    continue;
                }
                uint8_t fb_b = fb_end[-k];
                if (!g0) {
                    uint8_t n0 = blend_halo_nib((uint8_t)(bg_b & 0x0Fu), halo0, x, y0);
                    fb_b = (uint8_t)((fb_b & 0x0Fu) | (n0 << 4));
                }
                if (!g1) {
                    uint8_t n1 = blend_halo_nib((uint8_t)(bg_b >> 4), halo1, x, y1);
                    fb_b = (uint8_t)((fb_b & 0xF0u) | n1);
                }
                fb_end[-k] = fb_b;
            }
            continue;
        }

        const uint8_t *guard = has_guard ? ring->guard[gslot] : k_weather_zero_col;
        const uint8_t *h0 = ring->b2v_nz[h0i] ? ring->b2v[h0i] : k_weather_zero_col;
        const uint8_t *h1 = ring->b2v_nz[h1i] ? ring->b2v[h1i] : k_weather_zero_col;
        const uint8_t *h2 = ring->b2v_nz[h2i] ? ring->b2v[h2i] : k_weather_zero_col;
        const uint8_t *h3 = ring->b2v_nz[h3i] ? ring->b2v[h3i] : k_weather_zero_col;
        int pixel = l->origin + (l->left + x) * l->dx + l->top * l->dy;
        for (int y = 0; y < WEATHER_REGION_HEIGHT; ++y, pixel += l->dy) {
            if ((in_tabs_x && y >= 20 && y < 64) || guard[y] != 0u) continue;
            uint8_t bg_b = bg_col[y >> 1];
            uint8_t bn = (y & 1) ? (uint8_t)(bg_b >> 4) : (uint8_t)(bg_b & 0x0Fu);
            if (bn >= 15u) continue;
            unsigned halo = has_halo ? (unsigned)(h0[y] + h1[y] + h2[y] + h3[y] + 2) >> 2 : 0u;
            uint8_t out_n = blend_halo_nib(bn, halo, x, y);
            if (out_n >= 15u) continue;
            unsigned shift = ((unsigned)pixel & 1u) * 4u;
            f[pixel >> 1] = (uint8_t)((f[pixel >> 1] & ~(15u << shift)) | ((unsigned)out_n << shift));
        }
    }
}

static bool is_bento_card_size(int w, int h) {
    const int w1 = UI_HOME_GRID_CELL_W;
    const int w2 = UI_HOME_GRID_CELL_W * 2 + UI_HOME_GRID_GAP;
    const int h1 = UI_HOME_GRID_CELL_H;
    const int h2 = UI_HOME_GRID_CELL_H * 2 + UI_HOME_GRID_GAP;
    return (w == w1 || w == w2) && (h == h1 || h == h2);
}

static bool valid_region(EpdRect region) {
    const bool size_ok = (region.width == WEATHER_REGION_WIDTH && region.height == WEATHER_REGION_HEIGHT) ||
                         is_bento_card_size(region.width, region.height);
    return size_ok &&
        region.x >= 0 && region.y >= 0 &&
        region.x <= epd_rotated_display_width() - region.width &&
        region.y <= epd_rotated_display_height() - region.height;
}

static bool is_legacy_full_region(EpdRect region) {
    return region.width == WEATHER_REGION_WIDTH && region.height == WEATHER_REGION_HEIGHT;
}

static void draw_weather_emblem(uint8_t *f, int cx, int cy, weather_scene_t scene) {
    switch (scene) {
    case WEATHER_SCENE_SUN:
        epd_draw_circle(cx, cy, 13, 0, f);
        epd_draw_circle(cx, cy, 12, 0, f);
        for (int i = 0; i < 8; ++i) {
            static const int dx[8] = {0, 14, 20, 14, 0, -14, -20, -14};
            static const int dy[8] = {-20, -14, 0, 14, 20, 14, 0, -14};
            static const int ix[8] = {0, 10, 15, 10, 0, -10, -15, -10};
            static const int iy[8] = {-15, -10, 0, 10, 15, 10, 0, -10};
            stroke(f, cx + ix[i], cy + iy[i], cx + dx[i], cy + dy[i], 2, 0);
        }
        break;
    case WEATHER_SCENE_RAIN:
    case WEATHER_SCENE_STORM:
        epd_fill_circle(cx - 10, cy - 2, 11, 0, f);
        epd_fill_circle(cx + 2, cy - 9, 14, 0, f);
        epd_fill_circle(cx + 15, cy - 1, 10, 0, f);
        epd_fill_rect((EpdRect){cx - 10, cy - 3, 25, 12}, 0, f);
        epd_fill_circle(cx - 10, cy - 2, 8, 255, f);
        epd_fill_circle(cx + 2, cy - 9, 11, 255, f);
        epd_fill_circle(cx + 15, cy - 1, 7, 255, f);
        epd_fill_rect((EpdRect){cx - 10, cy - 3, 25, 9}, 255, f);
        if (scene == WEATHER_SCENE_STORM) {
            stroke(f, cx + 2, cy + 9, cx - 5, cy + 19, 3, 0);
            stroke(f, cx - 5, cy + 19, cx + 3, cy + 19, 3, 0);
            stroke(f, cx + 3, cy + 19, cx - 3, cy + 29, 3, 0);
        } else {
            stroke(f, cx - 10, cy + 13, cx - 14, cy + 23, 2, 0);
            stroke(f, cx, cy + 13, cx - 4, cy + 25, 2, 0);
            stroke(f, cx + 10, cy + 13, cx + 6, cy + 23, 2, 0);
        }
        break;
    case WEATHER_SCENE_SNOW:
        stroke(f, cx - 16, cy, cx + 16, cy, 2, 0);
        stroke(f, cx, cy - 16, cx, cy + 16, 2, 0);
        stroke(f, cx - 11, cy - 11, cx + 11, cy + 11, 2, 0);
        stroke(f, cx - 11, cy + 11, cx + 11, cy - 11, 2, 0);
        epd_fill_circle(cx, cy, 4, 0, f);
        break;
    case WEATHER_SCENE_FOG:
        for (int r = -1; r <= 1; ++r) {
            int y = cy + r * 11;
            int w = r == 0 ? 34 : 26;
            ui_fill_round_rect_raw(f, (EpdRect){cx - w / 2, y - 2, w, 4}, 2, r == 0 ? 0 : 0x50);
        }
        break;
    case WEATHER_SCENE_CLOUD:
    default:
        epd_fill_circle(cx - 11, cy + 2, 11, 0, f);
        epd_fill_circle(cx + 2, cy - 6, 14, 0, f);
        epd_fill_circle(cx + 15, cy + 3, 10, 0, f);
        epd_fill_rect((EpdRect){cx - 11, cy + 1, 26, 12}, 0, f);
        epd_fill_circle(cx - 11, cy + 2, 8, 255, f);
        epd_fill_circle(cx + 2, cy - 6, 11, 255, f);
        epd_fill_circle(cx + 15, cy + 3, 7, 255, f);
        epd_fill_rect((EpdRect){cx - 11, cy + 1, 26, 9}, 255, f);
        break;
    }
}

static void draw_bento_crop_1bpp(uint8_t *f, EpdRect region, weather_scene_t scene) {
    const uint8_t *cursor, *end;
    if (!background_scene(weather_backgrounds_packed, (size_t)(weather_backgrounds_end - weather_backgrounds_packed),
                          scene, &cursor, &end)) return;
    weather_bg_reader_t reader;
    if (!background_open(&reader, cursor, end)) return;
    uint8_t row[WEATHER_BACKGROUND_ROW_BYTES];
    int source_y = -1;
    const int off_x = (WEATHER_REGION_WIDTH - region.width) / 2;
    const int off_y = (WEATHER_REGION_HEIGHT - region.height) / 2;
    const int radius = ui_home_card_radius();
    for (int ly = 0; ly < region.height; ++ly) {
        int gy = off_y + ly;
        int sy = gy * WEATHER_HEIGHT / WEATHER_REGION_HEIGHT;
        if (sy < 0) sy = 0;
        if (sy >= WEATHER_HEIGHT) sy = WEATHER_HEIGHT - 1;
        while (source_y < sy) {
            if (!background_row(&reader, row)) { background_close(&reader); return; }
            ++source_y;
        }
        for (int lx = 0; lx < region.width; ++lx) {
            if (!ui_home_card_in_round_rect(lx, ly, region.width, region.height, radius)) continue;
            int gx = off_x + lx;
            int sx = gx * WEATHER_WIDTH / WEATHER_REGION_WIDTH;
            if (sx < 0) sx = 0;
            if (sx >= WEATHER_WIDTH) sx = WEATHER_WIDTH - 1;
            if (row[sx >> 3] & (1u << (sx & 7))) epd_draw_pixel(region.x + lx, region.y + ly, WEATHER_BACKGROUND_INK, f);
        }
    }
    background_close(&reader);
}

static void composite_bento_background(uint8_t *f, EpdRect region, weather_scene_t scene,
                                       const uint8_t *bg_4bpp, EpdRect tabs_rect) {
    if (!s_scratch) return;
    const int left = region.x, top = region.y, w = region.width, h = region.height;
    const int radius = ui_home_card_radius();
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; x += 2) {
            uint8_t p0 = ui_home_card_in_round_rect(x, y, w, h, radius)
                ? ui_read_pixel(f, left + x, top + y) : 15u;
            uint8_t p1 = (x + 1 < w && ui_home_card_in_round_rect(x + 1, y, w, h, radius))
                ? ui_read_pixel(f, left + x + 1, top + y) : 15u;
            s_scratch[((size_t)y * WEATHER_REGION_WIDTH + (size_t)x) / 2u] = (uint8_t)(p0 | (p1 << 4));
        }
    }
    ui_home_card_fill_face(f, region, 255);
    if (bg_4bpp) {
        const int off_x = (WEATHER_REGION_WIDTH - w) / 2;
        const int off_y = (WEATHER_REGION_HEIGHT - h) / 2;
        for (int lx = 0; lx < w; ++lx) {
            int sx = off_x + lx;
            if (sx < 0 || sx >= WEATHER_REGION_WIDTH) continue;
            const uint8_t *col = bg_4bpp + (size_t)sx * WEATHER_4BPP_COL_BYTES;
            for (int ly = 0; ly < h; ++ly) {
                if (!ui_home_card_in_round_rect(lx, ly, w, h, radius)) continue;
                int sy = off_y + ly;
                if (sy < 0 || sy >= WEATHER_REGION_HEIGHT) continue;
                uint8_t b = col[sy >> 1];
                uint8_t nib = (sy & 1) ? (uint8_t)(b >> 4) : (uint8_t)(b & 0x0Fu);
                if (nib < 15u) epd_draw_pixel(left + lx, top + ly, (uint8_t)(nib * 17u), f);
            }
        }
    } else {
        draw_bento_crop_1bpp(f, region, scene);
    }
    if (tabs_rect.width > 0 && tabs_rect.height > 0) {
        ui_fill_round_rect_raw(f, tabs_rect, 10, 255);
    }
    clear_foreground_halo(f, region);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; x += 2) {
            uint8_t packed = s_scratch[((size_t)y * WEATHER_REGION_WIDTH + (size_t)x) / 2u];
            if (packed == 255u) continue;
            uint8_t low = (uint8_t)((packed & 15u) << 4);
            uint8_t high = (uint8_t)(packed & 240u);
            if (low < 240u) epd_draw_pixel(left + x, top + y, low, f);
            if (x + 1 < w && high < 240u) epd_draw_pixel(left + x + 1, top + y, high, f);
        }
    }
}

static EpdRect bento_refresh_button(EpdRect region) {
    ui_home_card_size_t sz = ui_home_card_size_for_rect(region);
    if (sz == UI_HOME_SIZE_1X1) return (EpdRect){region.x + region.width - 54, region.y + 10, 44, 44};
    if (sz == UI_HOME_SIZE_2X1) return (EpdRect){region.x + region.width - 62, region.y + region.height - 58, 48, 48};
    if (sz == UI_HOME_SIZE_1X2) return (EpdRect){region.x + region.width - 60, region.y + region.height - 58, 48, 48};
    return (EpdRect){region.x + region.width - 68, region.y + region.height - 64, 52, 52};
}

static EpdRect bento_tabs_rect(EpdRect region) {
    ui_home_card_size_t sz = ui_home_card_size_for_rect(region);
    if (sz == UI_HOME_SIZE_2X2) return (EpdRect){region.x + region.width - 212, region.y + 16, 192, 42};
    if (sz == UI_HOME_SIZE_2X1) return (EpdRect){region.x + region.width - 196, region.y + 14, 176, 38};
    if (sz == UI_HOME_SIZE_1X2) return (EpdRect){region.x + 20, region.y + 62, region.width - 40, 38};
    return (EpdRect){0};
}

static void draw_bento_tabs(uint8_t *f, EpdRect tabs, bool tomorrow) {
    if (tabs.width <= 0 || tabs.height <= 0) return;
    int half = (tabs.width - 4) / 2;
    ui_fill_round_rect_raw(f, tabs, 10, 255);
    ui_draw_round_rect_raw(f, tabs, 10, 0x50);
    EpdRect active = {tabs.x + 2 + (tomorrow ? half : 0), tabs.y + 2, half, tabs.height - 4};
    ui_fill_round_rect_raw(f, active, 8, 0);
    int tab_px = ui_text_fit_px(ui_text_fit_px(22, half - 8, tabs.height - 8, "今日"),
                                half - 8, tabs.height - 8, "明日");
    int cy = tabs.y + tabs.height / 2;
    text(f, tabs.x + 2 + half / 2, cy, tab_px, "今日", EPD_DRAW_ALIGN_CENTER, tomorrow ? 0 : 15, tomorrow ? 15 : 0);
    text(f, tabs.x + 2 + half + half / 2, cy, tab_px, "明日", EPD_DRAW_ALIGN_CENTER, tomorrow ? 15 : 0, tomorrow ? 0 : 15);
}

static void draw_bento_weather(uint8_t *f, EpdRect region, bool tomorrow, const app_weather_view_t *view, int64_t now) {
    const ui_home_card_size_t sz = ui_home_card_size_for_rect(region);
    const EpdRect face = ui_home_card_begin(f, region);
    const int left = face.x, top = face.y, w = face.width, h = face.height;
    const weather_day_t *day = view->has_forecast ? weather_day_for(&view->forecast, now, tomorrow) : NULL;
    const EpdRect tabs = bento_tabs_rect(face);
    const EpdRect refresh = bento_refresh_button(face);
    char value[128];

    if (sz == UI_HOME_SIZE_1X1) {
        // 1×1 纯白高对比极简天气卡，不叠加风景底图。/ 1x1 pure-white high-contrast weather card without scenery bg.
        snprintf(value, sizeof(value), "%s", view->has_city ? view->city.name : ui_tr("选择城市"));
        fit_label(value, 24, w - 74);
        tx(f, left + 20, top + 32, 24, value);
        ui_draw_icon(f, refresh.x + refresh.width / 2, refresh.y + refresh.height / 2, 24, UI_ICON_REFRESH_CW, 0);

        weather_scene_t scene = day ? weather_scene(day->code) : WEATHER_SCENE_CLOUD;
        draw_weather_emblem(f, left + 56, top + 108, scene);
        if (day) {
            snprintf(value, sizeof(value), "%.0f°", day->max_c);
            tx(f, left + 112, top + 96, 46, value);
            snprintf(value, sizeof(value), "%.0f° / %.0f°", day->min_c, day->max_c);
            fit_label(value, 20, w - 128);
            tx(f, left + 112, top + 136, 20, value);
            snprintf(value, sizeof(value), "%s · %d%%", day->condition, day->humidity);
            fit_label(value, 20, w - 40);
            tx(f, left + 20, top + h - 32, 20, value);
        } else {
            tx(f, left + 112, top + 104, 42, "--°");
            const char *msg = view->state == APP_WEATHER_LOADING ? "正在获取…" :
                !view->has_city ? "点击选城" : "点击刷新";
            snprintf(value, sizeof(value), "%s", ui_tr(msg));
            fit_label(value, 20, w - 40);
            tx(f, left + 20, top + h - 32, 20, value);
        }
        ui_home_card_end(f, region);
        return;
    }

    if (sz == UI_HOME_SIZE_2X1) {
        snprintf(value, sizeof(value), "%s", view->has_city ? view->city.name : ui_tr("选择城市"));
        fit_label(value, 26, w - 252);
        tx(f, left + 24, top + 34, 26, value);
        int arrow = left + 34 + ui_text_fixed_width_px(26, value);
        ui_draw_icon(f, arrow, top + 34, 20, UI_ICON_CHEVRON_RIGHT, 0);
        draw_bento_tabs(f, tabs, tomorrow);

        if (day) {
            snprintf(value, sizeof(value), "%.0f / %.0f°", day->min_c, day->max_c);
            int px = 56;
            while (px > 40 && ui_text_fixed_width_px(px, value) > 320) --px;
            tx(f, left + 22, top + 110, px, value);
            snprintf(value, sizeof(value), "%s · %s %d%%", day->condition, ui_tr("湿度"), day->humidity);
            fit_label(value, 22, 350);
            tx(f, left + 24, top + h - 34, 22, value);
        } else {
            tx(f, left + 22, top + 110, 56, "--°");
            const char *msg = view->state == APP_WEATHER_LOADING ? "正在获取天气…" :
                view->notice[0] ? view->notice : !view->has_city ? "自动识别或手动选择城市" : "暂无预报";
            snprintf(value, sizeof(value), "%s", ui_tr(msg));
            fit_label(value, 22, 350);
            tx(f, left + 24, top + h - 34, 22, value);
        }

        if (weather_clock_valid(now)) weather_date_text(weather_local_day(now) + tomorrow, value, sizeof(value));
        else snprintf(value, sizeof(value), "%s", ui_tr("待校准时间"));
        fit_label(value, 20, 210);
        text(f, left + w - 24, top + 88, 20, value, EPD_DRAW_ALIGN_RIGHT, 0, 15);
        if (day) {
            char sr[16], ss[16];
            weather_time_text(day->sunrise, sr, sizeof(sr));
            weather_time_text(day->sunset, ss, sizeof(ss));
            snprintf(value, sizeof(value), "%s / %s", sr, ss);
            text(f, left + w - 24, top + 124, 21, value, EPD_DRAW_ALIGN_RIGHT, 0, 15);
        }
        ui_draw_icon(f, refresh.x + refresh.width / 2, refresh.y + refresh.height / 2, 28, UI_ICON_REFRESH_CW, 0);
    } else if (sz == UI_HOME_SIZE_1X2) {
        snprintf(value, sizeof(value), "%s", view->has_city ? view->city.name : ui_tr("选择城市"));
        fit_label(value, 26, w - 62);
        tx(f, left + 20, top + 34, 26, value);
        int arrow = left + 28 + ui_text_fixed_width_px(26, value);
        ui_draw_icon(f, arrow, top + 34, 20, UI_ICON_CHEVRON_RIGHT, 0);
        draw_bento_tabs(f, tabs, tomorrow);

        if (weather_clock_valid(now)) weather_date_text(weather_local_day(now) + tomorrow, value, sizeof(value));
        else snprintf(value, sizeof(value), "%s", ui_tr("请先校准时间"));
        fit_label(value, 20, w - 40);
        tx(f, left + 20, top + 124, 20, value);

        if (day) {
            snprintf(value, sizeof(value), "%.0f / %.0f°", day->min_c, day->max_c);
            int px = 54;
            while (px > 36 && ui_text_fixed_width_px(px, value) > w - 36) --px;
            tx(f, left + 18, top + 190, px, value);
            snprintf(value, sizeof(value), "%s", day->condition);
            fit_label(value, 24, w - 40);
            tx(f, left + 20, top + 244, 24, value);
        } else {
            tx(f, left + 18, top + 190, 54, "--°");
            const char *msg = view->state == APP_WEATHER_LOADING ? "正在获取…" :
                view->notice[0] ? view->notice : !view->has_city ? "点击选城" : "暂无预报";
            snprintf(value, sizeof(value), "%s", ui_tr(msg));
            fit_label(value, 22, w - 40);
            tx(f, left + 20, top + 244, 22, value);
        }

        ui_fill_rect_fast((EpdRect){left + 20, top + 280, w - 40, 1}, 0x90, f);
        tc(f, left + w / 4 + 8, top + 312, 20, "湿度");
        tc(f, left + (w * 3) / 4 - 8, top + 312, 20, "日出/日落");
        if (day) snprintf(value, sizeof(value), "%d%%", day->humidity);
        else snprintf(value, sizeof(value), "--%%");
        tc(f, left + w / 4 + 8, top + 350, 28, value);
        if (day) {
            char sr[16], ss[16];
            weather_time_text(day->sunrise, sr, sizeof(sr));
            weather_time_text(day->sunset, ss, sizeof(ss));
            snprintf(value, sizeof(value), "%s", sr);
            tc(f, left + (w * 3) / 4 - 8, top + 342, 22, value);
            snprintf(value, sizeof(value), "%s", ss);
            tc(f, left + (w * 3) / 4 - 8, top + 368, 22, value);
        } else {
            tc(f, left + (w * 3) / 4 - 8, top + 350, 24, "--:--");
        }
        if (view->state == APP_WEATHER_LOADING) snprintf(value, sizeof(value), "%s", ui_tr("正在更新…"));
        else if (day) {
            char upd[16];
            weather_time_text(view->forecast.fetched, upd, sizeof(upd));
            snprintf(value, sizeof(value), ui_tr("%s 更新"), upd);
        } else snprintf(value, sizeof(value), "%s", ui_tr("点击刷新"));
        fit_label(value, 19, w - 84);
        tx(f, left + 20, refresh.y + refresh.height / 2, 19, value);
        ui_draw_icon(f, refresh.x + refresh.width / 2, refresh.y + refresh.height / 2, 28, UI_ICON_REFRESH_CW, 0);
    } else {
        // UI_HOME_SIZE_2X2 (628x452 Bento card)
        snprintf(value, sizeof(value), "%s", view->has_city ? view->city.name : ui_tr("选择城市"));
        fit_label(value, 28, w - 268);
        tx(f, left + 24, top + 36, 28, value);
        int arrow = left + 34 + ui_text_fixed_width_px(28, value);
        ui_draw_icon(f, arrow, top + 36, 22, UI_ICON_CHEVRON_RIGHT, 0);
        draw_bento_tabs(f, tabs, tomorrow);

        if (weather_clock_valid(now)) weather_date_text(weather_local_day(now) + tomorrow, value, sizeof(value));
        else snprintf(value, sizeof(value), "%s", ui_tr("请先校准日期与时间"));
        tx(f, left + 24, top + 90, 22, value);

        if (day) {
            snprintf(value, sizeof(value), "%.0f / %.0f°", day->min_c, day->max_c);
            int px = 78;
            while (px > 54 && ui_text_fixed_width_px(px, value) > w - 48) --px;
            tx(f, left + 22, top + 164, px, value);
            snprintf(value, sizeof(value), "%s", day->condition);
            fit_label(value, 26, w - 48);
            tx(f, left + 24, top + 226, 26, value);
        } else {
            tx(f, left + 22, top + 164, 78, "--°");
            const char *message = view->state == APP_WEATHER_LOADING ? "正在获取天气…" :
                view->notice[0] ? view->notice : !view->has_city ? "自动识别或手动选择城市" : "暂无这一天的有效预报";
            snprintf(value, sizeof(value), "%s", ui_tr(message));
            fit_label(value, 23, w - 48);
            tx(f, left + 24, top + 226, 23, value);
        }
        tx(f, left + 24, top + 264, 20, "最低 / 最高 · °C");
        int c0 = left + w / 6, c1 = left + w / 2, c2 = left + (w * 5) / 6;
        tc(f, c0, top + 308, 21, "白天湿度");
        solar_event(f, c1, top + 310, true);
        solar_event(f, c2, top + 310, false);
        if (day) snprintf(value, sizeof(value), "%d%%", day->humidity);
        else snprintf(value, sizeof(value), "--%%");
        tc(f, c0, top + 350, 32, value);
        weather_time_text(day ? day->sunrise : 0, value, sizeof(value));
        tc(f, c1, top + 350, 32, value);
        weather_time_text(day ? day->sunset : 0, value, sizeof(value));
        tc(f, c2, top + 350, 32, value);

        if (view->state == APP_WEATHER_LOADING) snprintf(value, sizeof(value), "%s", ui_tr("正在更新…"));
        else if (view->notice[0]) {
            const bool cached = day && (view->forecast.stale || now >= view->forecast.fresh);
            snprintf(value, sizeof(value), "%s%s", cached ? ui_tr("缓存 · ") : "", view->notice);
        } else if (day) {
            char updated[16];
            weather_time_text(view->forecast.fetched, updated, sizeof(updated));
            snprintf(value, sizeof(value), ui_tr("%s 更新%s"), updated,
                     view->forecast.stale || now >= view->forecast.fresh ? ui_tr(" · 缓存") : "");
        } else {
            snprintf(value, sizeof(value), "%s", ui_tr("点城市名称设置，或重试刷新"));
        }
        const int footer = refresh.y + refresh.height / 2;
        fit_label(value, 20, w - 104);
        tx(f, left + 24, footer, 20, value);
        ui_draw_icon(f, refresh.x + refresh.width / 2, footer, 32, UI_ICON_REFRESH_CW, 0);
    }

    if (day) {
        weather_scene_t scene = weather_scene(day->code);
        composite_bento_background(f, face, scene, find_cached_scene(scene), tabs);
        draw_bento_tabs(f, tabs, tomorrow);
    }
    ui_home_card_end(f, region);
}

static EpdRect refresh_button(EpdRect region) {
    // 底部预留16px，放大后的点击范围不进入导航扩展热区。
    // Keep 16px below the enlarged hit area so it stays outside navigation's expanded touch zone.
    return (EpdRect){region.x+600,region.y+region.height-80,64,64};
}
void ui_weather_draw(uint8_t *f, EpdRect region, bool tomorrow, const app_weather_view_t *view, int64_t now) {
    if (!f || !view || !valid_region(region)) return;
    if (!is_legacy_full_region(region)) {
        draw_bento_weather(f, region, tomorrow, view, now);
        return;
    }
    const int left=region.x,top=region.y;
    const weather_day_t *day = view->has_forecast ? weather_day_for(&view->forecast, now, tomorrow) : NULL;
    EpdRect tabs = {left+448,top+20,200,44};
    weather_fill_rect_fast(f,region,255);
    char value[128];
    snprintf(value,sizeof(value),"%s",view->has_city ? view->city.name : ui_tr("选择城市"));
    fit_label(value,30,360);
    tx(f,left+36,top+42,30,value);
    int arrow = left+46 + ui_text_fixed_width_px(30,value);
    ui_draw_icon(f,arrow,top+42,24,UI_ICON_CHEVRON_RIGHT,0);
    weather_fill_rect_fast(f,tabs,255);
    weather_fill_rect_fast(f,(EpdRect){left+450+(tomorrow?98:0),top+22,96,40},0);
    int tab_px = ui_text_fit_px(ui_text_fit_px(24,88,36,"今日"),88,36,"明日");
    text(f,left+498,top+42,tab_px,"今日",EPD_DRAW_ALIGN_CENTER,tomorrow?0:15,tomorrow?15:0);
    text(f,left+596,top+42,tab_px,"明日",EPD_DRAW_ALIGN_CENTER,tomorrow?15:0,tomorrow?0:15);
    if (weather_clock_valid(now)) weather_date_text(weather_local_day(now)+tomorrow,value,sizeof(value));
    else snprintf(value,sizeof(value),ui_tr("请先校准日期与时间"));
    tx(f,left+36,top+101,24,value);
    if (day) {
        snprintf(value,sizeof(value),"%.0f / %.0f°",day->min_c,day->max_c);
        int px=84;while(px>58&&ui_text_fixed_width_px(px,value)>612)--px;
        tx(f,left+32,top+178,px,value);
        snprintf(value,sizeof(value),"%s",day->condition);fit_label(value,28,612);
        tx(f,left+36,top+243,28,value);
    } else {
        tx(f,left+32,top+178,84,"--°");
        const char *message = view->state == APP_WEATHER_LOADING ? "正在获取天气…" :
            view->notice[0] ? view->notice : !view->has_city ? "自动识别或手动选择城市" : "暂无这一天的有效预报";
        snprintf(value,sizeof(value),"%s",ui_tr(message));fit_label(value,24,612);
        tx(f,left+36,top+243,24,value);
    }
    tx(f,left+36,top+282,21,"最低 / 最高 · °C");
    tc(f,left+126,top+326,22,"白天湿度");
    solar_event(f,left+342,top+329,true);solar_event(f,left+558,top+329,false);
    if(day)snprintf(value,sizeof(value),"%d%%",day->humidity);else snprintf(value,sizeof(value),"--%%");
    tc(f,left+126,top+369,34,value);
    weather_time_text(day?day->sunrise:0,value,sizeof(value));tc(f,left+342,top+369,34,value);
    weather_time_text(day?day->sunset:0,value,sizeof(value));tc(f,left+558,top+369,34,value);
    if(view->state==APP_WEATHER_LOADING)snprintf(value,sizeof(value),ui_tr("正在更新…"));
    else if (view->notice[0]) {
        const bool cached = day && (view->forecast.stale || now >= view->forecast.fresh);
        snprintf(value, sizeof(value), "%s%s", cached ? ui_tr("缓存 · ") : "", view->notice);
    }
    else if(day) {
        char updated[16];weather_time_text(view->forecast.fetched,updated,sizeof(updated));
        snprintf(value,sizeof(value),ui_tr("%s 更新%s"),updated,
            view->forecast.stale||now>=view->forecast.fresh?ui_tr(" · 缓存"):"");
    } else snprintf(value,sizeof(value),ui_tr("点城市名称设置，或重试刷新"));
    const EpdRect refresh=refresh_button(region);
    const int footer=refresh.y+refresh.height/2;
    fit_label(value,21,400);tx(f,left+36,footer,21,value);
    ui_draw_icon(f,refresh.x+refresh.width/2,footer,36,UI_ICON_REFRESH_CW,0);
    if (!day) return;
    weather_scene_t scene = weather_scene(day->code);
    const uint8_t *bg_4bpp = find_cached_scene(scene);
    if (bg_4bpp) {
        composite_4bpp_soft_halo(f, region, bg_4bpp);
        return;
    }
    if (!s_scratch) return;
    // 按逻辑坐标暂存，兼容面板旋转；不额外分配整屏缓冲。
    // Save logical coordinates to support panel rotation without another full-screen buffer.
    for(int y=0;y<region.height;y++)for(int x=0;x<region.width;x+=2)
        s_scratch[((size_t)y*WEATHER_REGION_WIDTH+x)/2] =
            ui_read_pixel(f,left+x,y+top) | (ui_read_pixel(f,left+x+1,y+top)<<4);
    weather_fill_rect_fast(f,region,255);
    draw_background(f,region,scene);
    weather_fill_rect_fast(f,tabs,255);
    clear_foreground_halo(f,region);
    for(int y=0;y<region.height;y++)for(int x=0;x<region.width;x+=2){
        uint8_t packed=s_scratch[((size_t)y*WEATHER_REGION_WIDTH+x)/2];
        if(packed==255)continue;
        uint8_t low=(packed&15)<<4,high=packed&240;
        if(low<240)epd_draw_pixel(left+x,y+top,low,f);
        if(high<240)epd_draw_pixel(left+x+1,y+top,high,f);
    }
}
ui_weather_action_t ui_weather_hit(EpdRect region, int x, int y) {
    if (!valid_region(region)||x<region.x||x>=region.x+region.width||
        y<region.y||y>=region.y+region.height) return UI_WEATHER_NONE;
    if (!is_legacy_full_region(region)) {
        const EpdRect face = ui_home_card_face_rect(region);
        EpdRect refresh = bento_refresh_button(face);
        if (x >= refresh.x - 6 && x < refresh.x + refresh.width + 6 &&
            y >= refresh.y - 6 && y < refresh.y + refresh.height + 6)
            return UI_WEATHER_REFRESH;
        EpdRect tabs = bento_tabs_rect(face);
        if (tabs.width > 0 && x >= tabs.x && x < tabs.x + tabs.width &&
            y >= tabs.y - 6 && y < tabs.y + tabs.height + 6) {
            return x < tabs.x + tabs.width / 2 ? UI_WEATHER_TODAY : UI_WEATHER_TOMORROW;
        }
        int lx = x - face.x, ly = y - face.y;
        ui_home_card_size_t sz = ui_home_card_size_for_rect(region);
        if (sz == UI_HOME_SIZE_1X1) {
            return ly < 64 ? UI_WEATHER_CITY : UI_WEATHER_SETTINGS;
        }
        if (ly >= 8 && ly < 62 && lx >= 12 && lx < face.width - (sz == UI_HOME_SIZE_1X2 ? 20 : 216)) {
            return UI_WEATHER_CITY;
        }
        return UI_WEATHER_NONE;
    }
    EpdRect refresh=refresh_button(region);
    if(x>=refresh.x&&x<refresh.x+refresh.width&&y>=refresh.y&&y<refresh.y+refresh.height)
        return UI_WEATHER_REFRESH;
    x-=region.x;y-=region.y;
    if (y >= 16 && y < 70) {
        if (x >= 448 && x < 648) return x < 548 ? UI_WEATHER_TODAY : UI_WEATHER_TOMORROW;
        if (x >= 24 && x < 432) return UI_WEATHER_CITY;
    }
    return UI_WEATHER_NONE;
}
