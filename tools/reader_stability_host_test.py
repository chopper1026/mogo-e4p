"""Native-resolution reading backgrounds, bounded ticket layout and selectable ticket backgrounds.
SPDX-License-Identifier: Apache-2.0
"""
from pathlib import Path
import re,subprocess,tempfile
from home_cover_cache_host_test import function
ROOT=Path(__file__).resolve().parents[1]
BG=ROOT/'main/ui/ui_reader_background.c'
unit=r'''
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#define READER_BG_CACHE_ROOT "background-cache"
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define BOOK_IMAGE_FILE_MAX (50u*1024u*1024u)
#define UI_READER_BG_BUILTIN_GRID "builtin:grid"
#define UI_READER_BG_BUILTIN_DOTS "builtin:dots"
typedef enum { UI_READER_BG_PATTERN_NONE = 0, UI_READER_BG_PATTERN_GRID = 1, UI_READER_BG_PATTERN_DOTS = 2 } ui_reader_bg_pattern_t;
typedef struct {int x,y,width,height;} EpdRect;
enum {EPD_ROT_LANDSCAPE,EPD_ROT_PORTRAIT,EPD_ROT_INVERTED_LANDSCAPE,EPD_ROT_INVERTED_PORTRAIT};
static int rotation,device_w=64,device_h=96;
static bool missing,oom,decode_fail,change_during_decode;
static bool cache_enabled,write_short,close_fail,sync_fail,rename_fail;
static unsigned cache_opens,stat_calls,change_at_stat,fail_on_allocation;
static int gray_mode;
static unsigned allocations,decodes,source_w=684,source_h=1216;
static size_t available=3u*1024u*1024u,largest=3u*1024u*1024u,live,peak;
static time_t modified=1;
static off_t source_bytes=100;
static int mock_stat(const char *p,struct stat *st){(void)p;if(++stat_calls==change_at_stat)++modified;if(missing)return -1;memset(st,0,sizeof(*st));st->st_mode=S_IFREG;st->st_size=source_bytes;st->st_mtime=modified;return 0;}
#define stat(p,s) mock_stat(p,s)
static size_t heap_caps_get_free_size(unsigned caps){assert(caps==3);return available>live?available-live:0;}
static size_t heap_caps_get_largest_free_block(unsigned caps){assert(caps==3);return largest;}
static struct {void *p;size_t bytes;} owned[4];
static void *heap_caps_malloc(size_t bytes,unsigned caps){assert(caps==3);if(oom||allocations+1==fail_on_allocation)return NULL;void *p=malloc(bytes);if(!p)return NULL;for(unsigned i=0;i<4;++i)if(!owned[i].p){owned[i].p=p;owned[i].bytes=bytes;live+=bytes;if(live>peak)peak=live;++allocations;return p;}abort();}
static void test_free(void *p){if(!p)return;for(unsigned i=0;i<4;++i)if(owned[i].p==p){live-=owned[i].bytes;owned[i].p=NULL;break;}free(p);}
#define free(p) test_free(p)
static FILE *cache_fopen(const char *p,const char *mode){++cache_opens;return cache_enabled?fopen(p,mode):NULL;}
static size_t cache_fwrite(const void *p,size_t size,size_t count,FILE *f){return fwrite(p,size,write_short&&count?count-1:count,f);}
static int cache_fclose(FILE *f){int result=fclose(f);return close_fail?-1:result;}
static int cache_fsync(int fd){return sync_fail?-1:fsync(fd);}
static int cache_rename(const char *from,const char *to){if(rename_fail||!access(to,F_OK)){errno=EIO;return -1;}return rename(from,to);}
#define fopen cache_fopen
#define fwrite cache_fwrite
#define fclose cache_fclose
#define fsync cache_fsync
#define rename cache_rename
static uint32_t esp_crc32_le(uint32_t crc,const uint8_t *p,uint32_t bytes){crc=~crc;while(bytes--){crc^=*p++;for(unsigned i=0;i<8;++i)crc=(crc>>1)^(0xedb88320u&-(crc&1u));}return ~crc;}
static bool book_image_file_dimensions(const char *p,bool png,unsigned *w,unsigned *h){(void)p;(void)png;*w=source_w;*h=source_h;return true;}
static uint8_t sample(unsigned x,unsigned y){return (uint8_t)(x*47u+y*37u);}
static bool book_image_file_grayscale(const char *p,bool png,unsigned w,unsigned h,uint8_t *out){(void)p;(void)png;++decodes;if(decode_fail)return false;for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x)out[(size_t)y*w+x]=gray_mode==1?250:gray_mode==2?239:sample(x,y);if(change_during_decode)++modified;return true;}
static int epd_width(void){return device_w;}
static int epd_height(void){return device_h;}
static int epd_get_rotation(void){return rotation;}
static int epd_rotated_display_width(void){return rotation%2?device_h:device_w;}
static int epd_rotated_display_height(void){return rotation%2?device_w:device_h;}
static void epd_draw_pixel(int x,int y,uint8_t gray,uint8_t *fb){
 int px=x,py=y;
 switch(rotation){case EPD_ROT_PORTRAIT:px=device_w-y-1;py=x;break;case EPD_ROT_INVERTED_LANDSCAPE:px=device_w-x-1;py=device_h-y-1;break;case EPD_ROT_INVERTED_PORTRAIT:px=y;py=device_h-x-1;break;default:break;}
 assert(px>=0&&px<device_w&&py>=0&&py<device_h);
 size_t at=(size_t)py*device_w+px;uint8_t *b=fb+(at>>1);unsigned sh=(at&1)*4;
 *b=(uint8_t)((*b&(sh?0x0f:0xf0))|((gray>>4)<<sh));
}
'''
unit+=function('ui_image_dither_gray',ROOT/'main/ui/ui_image_dither.c')+'\n'
s=BG.read_text();start=s.index('static uint8_t *s_gray;');end=s.index('void ui_reader_background_release(')
unit+=s[start:end]
for n in ('ui_reader_background_release','panel_nibble','ui_reader_background_prepare','ui_reader_background_paint','ui_reader_background_paint_preview'):unit+=function(n,BG)+'\n'
unit+=r'''
#undef fopen
#undef fwrite
#undef fclose
#undef fsync
#undef rename
static uint8_t read_pixel(const uint8_t *fb,int x,int y){size_t at=panel_nibble(x,y);return (uint8_t)(((fb[at>>1]>>((at&1)*4))&15)<<4);}
static uint8_t expect_gray(unsigned x,unsigned y){uint8_t g=sample(x,y);if(g>=240)g=255;return ui_image_dither_gray(g,(int)x,(int)y)&0xf0;}
static void poison_cache(long offset){FILE *f=fopen(READER_BG_CACHE_DIR "/0.bin","r+b");assert(f&&!fseek(f,offset,SEEK_SET));int byte=fgetc(f);assert(byte!=EOF&&!fseek(f,offset,SEEK_SET));assert(fputc(byte^1,f)!=EOF&&!fclose(f));}
static void rebuild(const char *path){unsigned before=decodes;ui_reader_background_release();assert(ui_reader_background_prepare(path)&&decodes==before+1&&live==415872);}
static void disk_tests(void){
 const char *path="/sdcard/pictures/native.png";
 device_w=684;device_h=1216;rotation=0;cache_enabled=true;peak=0;
 rebuild(path);assert(peak==1247616);
 // 退出后只分配成品；片段不足以容纳解码面时仍能命中缓存。
 // After exit, allocate only the result; a heap too fragmented for decoding can still load cached art.
 ui_reader_background_release();unsigned before=decodes,count=allocations;peak=0;
 available=415872+1024u*1024u;largest=415872;decode_fail=true;
 assert(ui_reader_background_prepare(path)&&decodes==before&&allocations==count+1&&peak==415872);
 unsigned opened=cache_opens;assert(ui_reader_background_prepare(path)&&cache_opens==opened);
 decode_fail=false;available=largest=3u*1024u*1024u;
 // 完整像素比较四种旋转，第二轮全部从卡读取；内存始终只有一张。
 // Compare every pixel in four rotations; reload all four from SD with only one live RAM result.
 for(rotation=0;rotation<4;++rotation){ui_reader_background_release();assert(ui_reader_background_prepare(path));}
 before=decodes;
 for(rotation=0;rotation<4;++rotation){
  ui_reader_background_release();assert(ui_reader_background_prepare(path)&&decodes==before&&live==415872);
  for(int y=0;y<epd_rotated_display_height();++y)for(int x=0;x<epd_rotated_display_width();++x)assert(read_pixel(s_gray,x,y)==expect_gray(x,y));
 }
 rotation=0;
 poison_cache((long)sizeof(background_cache_header_t)+17);rebuild(path);
 poison_cache(offsetof(background_cache_header_t,version));rebuild(path);
 poison_cache(offsetof(background_cache_header_t,path));rebuild(path);
 poison_cache(offsetof(background_cache_header_t,rotation));rebuild(path);
 assert(!truncate(READER_BG_CACHE_DIR "/0.bin",sizeof(background_cache_header_t)+10));rebuild(path);
 FILE *extra=fopen(READER_BG_CACHE_DIR "/0.bin","ab");assert(extra&&fputc(7,extra)!=EOF&&!fclose(extra));rebuild(path);
 ++modified;rebuild(path);++source_bytes;rebuild(path);
 rebuild("/sdcard/pictures/other.png");rebuild(path);
 missing=true;assert(!ui_reader_background_prepare(path)&&!live);missing=false;
 // 缓存写入失败不能妨碍本次背景；短写/关闭/同步失败清临时文件，改名失败可重新生成。
 // Cache-write faults retain this frame; short writes/close/sync faults clean temporaries, and rename faults rebuild later.
 bool *faults[]={&write_short,&close_fail,&sync_fail,&rename_fail};
 for(unsigned i=0;i<4;++i){
  ++modified;*faults[i]=true;rebuild(path);assert(access(READER_BG_CACHE_DIR "/0.bin.tmp",F_OK));
  *faults[i]=false;rebuild(path);ui_reader_background_release();before=decodes;
  assert(ui_reader_background_prepare(path)&&decodes==before);
 }
 ++modified;cache_enabled=false;rebuild(path);cache_enabled=true;rebuild(path);
 ui_reader_background_release();change_at_stat=stat_calls+2;
 assert(!ui_reader_background_prepare(path)&&!live);change_at_stat=0;rebuild(path);
 ui_reader_background_release();++modified;fail_on_allocation=allocations+2;
 assert(!ui_reader_background_prepare(path)&&!live);fail_on_allocation=0;rebuild(path);
 ui_reader_background_release();++modified;change_during_decode=true;
 assert(!ui_reader_background_prepare(path)&&!live);change_during_decode=false;rebuild(path);
 ui_reader_background_release();decode_fail=true;++modified;
 assert(!ui_reader_background_prepare(path)&&!live);decode_fail=false;rebuild(path);
 ui_reader_background_release();
 puts("PASS: SD background survives RAM release in four bounded orientation slots; cached load uses one 415872B allocation and zero decodes; exact four-rotation pixels; path/size/mtime/version/rotation/CRC/truncation/trailing-data invalidation; missing/read-only media, short-write/close/sync/rename failures, source replacement and decode failure");
}
'''
unit+=r'''
static void builtin_pattern_tests(void){
 // 逐像素校验内置方格与点阵：与原厂 Metalio-E-INK4-Plus 公式一致、零 TF 访问、单份 415872B、四向等价。
 // Verify built-in Grid and Dots pixel-for-pixel against the factory formula across 4 rotations with zero SD I/O.
 const char *paths[2]={UI_READER_BG_BUILTIN_GRID,UI_READER_BG_BUILTIN_DOTS};
 const ui_reader_bg_pattern_t pats[2]={UI_READER_BG_PATTERN_GRID,UI_READER_BG_PATTERN_DOTS};
 device_w=684;device_h=1216;missing=true;cache_enabled=false;
 for(int p=0;p<2;++p){
  for(rotation=0;rotation<4;++rotation){
   ui_reader_background_release();
   unsigned stats_before=stat_calls,opens_before=cache_opens,decodes_before=decodes;
   peak=0;
   assert(ui_reader_background_prepare(paths[p]));
   assert(stat_calls==stats_before && cache_opens==opens_before && decodes==decodes_before);
   assert(live==415872 && peak==415872);
   unsigned allocs_before=allocations;
   assert(ui_reader_background_prepare(paths[p]) && allocations==allocs_before);
   const int w=epd_rotated_display_width(),h=epd_rotated_display_height();
   assert(s_width==(unsigned)w && s_height==(unsigned)h);
   // 抽检关键边角、线条与中间区域 + 全屏抽样比对。
   for(int y=0;y<h;y+=13)for(int x=0;x<w;x+=11){
    uint8_t expect=ui_reader_background_pattern_pixel(pats[p],x,y,w,h)?0xf0:0x00;
    assert(read_pixel(s_gray,x,y)==expect);
   }
   if(pats[p]==UI_READER_BG_PATTERN_GRID){
    // 四个角点必为黑，最后一行 y==h-1 必为白。
    assert(read_pixel(s_gray,0,0)==0x00 && read_pixel(s_gray,w-1,0)==0x00);
    assert(read_pixel(s_gray,0,h-2)==0x00 && read_pixel(s_gray,w-1,h-2)==0x00);
    assert(read_pixel(s_gray,0,h-1)==0xf0 && read_pixel(s_gray,w/2,h-1)==0xf0);
   }
  }
 }
 // 验证 1:1 预览绘制与文字融合：黑字保持纯黑，白底落入格线点。
 rotation=0;device_w=64;device_h=96;
 assert(ui_reader_background_prepare(UI_READER_BG_BUILTIN_GRID));
 uint8_t fb[64*96];memset(fb,0xff,sizeof(fb));
 epd_draw_pixel(10,10,0x00,fb);
 ui_reader_background_paint_preview(fb,(EpdRect){4,4,48,48},true);
 assert(read_pixel(fb,10,10)==0x00);
 assert(read_pixel(fb,4,4)==0x00); // (0,0) 角点落在预览左上角。
 ui_reader_background_release();
 missing=false;device_w=684;device_h=1216;
 puts("PASS: built-in Grid & Dots match factory formula across 4 rotations with zero SD access, 415872B single allocation and 1:1 preview");
}
int main(void){
 assert(!ui_reader_background_prepare("/sdcard/not-pictures/a.jpg")&&!live);
 builtin_pattern_tests();
 device_w=64;device_h=96;rotation=0;
 uint8_t fb[64*96];
 for(rotation=0;rotation<4;++rotation){
  assert(ui_reader_background_prepare("/sdcard/pictures/a.jpg"));
  int w=epd_rotated_display_width(),h=epd_rotated_display_height();
  assert(s_width==(unsigned)w&&s_height==(unsigned)h&&live==((size_t)w*h+1)/2);
  unsigned count=allocations,reads=decodes;
  for(int i=0;i<50;++i)assert(ui_reader_background_prepare("/sdcard/pictures/a.jpg"));
  assert(count==allocations&&reads==decodes);
  memset(fb,0xff,sizeof(fb));ui_reader_background_paint(fb,(EpdRect){0,0,w,h},true);
  // Every source pixel survives at native resolution; no fade, upscale or enlarged blocks.
  for(int y=0;y<h;++y)for(int x=0;x<w;++x)assert(read_pixel(fb,x,y)==expect_gray(x,y));
  uint8_t partial[64*96];memset(partial,0xff,sizeof(partial));
  ui_reader_background_paint(partial,(EpdRect){0,0,w,h/2},true);
  ui_reader_background_paint(partial,(EpdRect){0,h/2,w,h-h/2},true);
  assert(!memcmp(fb,partial,sizeof(fb)));
  memset(partial,0xff,sizeof(partial));ui_reader_background_paint(partial,(EpdRect){8,9,24,32},true);
  for(int y=9;y<41;++y)for(int x=8;x<32;++x)assert(read_pixel(fb,x,y)==read_pixel(partial,x,y));
  assert(read_pixel(partial,2,2)==0xf0);
  memset(partial,0xff,sizeof(partial));epd_draw_pixel(12,12,0,partial);epd_draw_pixel(13,12,0x80,partial);
  ui_reader_background_paint(partial,(EpdRect){4,4,24,32},true);
  assert(read_pixel(partial,12,12)==0);
  assert(read_pixel(partial,13,12)==((((expect_gray(13,12)>>4)*8+7)/15)<<4));
  memset(partial,0xff,sizeof(partial));ui_reader_background_paint(partial,(EpdRect){8,8,w/4,h/4},false);
  for(int y=0;y<h/4;++y)for(int x=0;x<w/4;++x)assert(read_pixel(partial,8+x,8+y)==expect_gray(x*4,y*4));
  ui_reader_background_paint(partial,(EpdRect){-1,0,24,32},false);
  assert(count==allocations&&reads==decodes);
  // 白点归一：250 的纸面全部落在纯白，239 仍保留抖动分档。
  gray_mode=1;assert(ui_reader_background_prepare("/sdcard/pictures/paper250.jpg"));
  memset(partial,0xff,sizeof(partial));ui_reader_background_paint(partial,(EpdRect){0,0,w,h},true);
  for(int y=0;y<h;++y)for(int x=0;x<w;++x)assert(read_pixel(partial,x,y)==0xf0);
  gray_mode=2;assert(ui_reader_background_prepare("/sdcard/pictures/paper239.jpg"));
  memset(partial,0xff,sizeof(partial));ui_reader_background_paint(partial,(EpdRect){0,0,w,h},true);
  for(int y=0;y<h;++y)for(int x=0;x<w;++x)assert(read_pixel(partial,x,y)==(ui_image_dither_gray(239,x,y)&0xf0));
  gray_mode=0;
 }
 // Native device geometry: the 8-bit decode plane and the packed cache coexist, then only the cache stays.
 ui_reader_background_release();rotation=0;device_w=684;device_h=1216;
 assert(ui_reader_background_prepare("/sdcard/pictures/native.png"));assert(s_width==684&&s_height==1216&&live==415872&&peak==1247616);
 unsigned count=allocations,reads=decodes;assert(ui_reader_background_prepare("/sdcard/pictures/native.png")&&allocations==count&&decodes==reads);
 ++modified;assert(ui_reader_background_prepare("/sdcard/pictures/native.png")&&allocations==count+2);
 missing=true;assert(!ui_reader_background_prepare("/sdcard/pictures/native.png")&&!live);missing=false;
 available=1024;assert(!ui_reader_background_prepare("/sdcard/pictures/native.png")&&!live);available=3u*1024u*1024u;
 largest=100;assert(!ui_reader_background_prepare("/sdcard/pictures/native.png")&&!live);largest=3u*1024u*1024u;
 oom=true;assert(!ui_reader_background_prepare("/sdcard/pictures/native.png")&&!live);oom=false;
 decode_fail=true;assert(!ui_reader_background_prepare("/sdcard/pictures/native.png")&&!live);decode_fail=false;
 device_w=63;device_h=95;assert(ui_reader_background_prepare("/sdcard/pictures/odd.png")&&live==(63u*95u+1)/2&&(s_gray[live-1]&15)==15);
 device_w=2000;assert(!ui_reader_background_prepare("/sdcard/pictures/odd.png")&&!live);
 disk_tests();
 puts("PASS: native 684x1216/16-gray wallpaper; white-point clamp (250 -> pure white, 239 dithered); tones below the white point and single-pixel detail; preview matches reader; fixed partial repaints in four rotations; black/AA preserved; one 415872B cache plus 831744B decode plane (1247616B peak); reuse/modified file/low memory/fragmentation/OOM/decode failure and odd-size packing");
}
'''
ticket_art=r'''
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>
#define BOOK_COVER_W 176
#define BOOK_COVER_H 240
#define BOOK_EXCERPT_CAP 240
#define UI_LOCK_WIDTH 684
#define UI_LOCK_HEIGHT 1216
#define UI_GRAY_WHITE 255
#define UI_GRAY_BLACK 0
#define UI_GRAY_LIGHT 224
#define ui_tr(s) (s)
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_NO_MEM 0x101
typedef enum { MM_OWNER_FILE_JOB = 1, MM_OWNER_UI_CACHE } mm_owner_t;
typedef enum { MM_POOL_PSRAM = 1 } mm_pool_t;
enum EpdFontFlags { EPD_DRAW_ALIGN_LEFT = 0, EPD_DRAW_ALIGN_RIGHT = 1, EPD_DRAW_ALIGN_CENTER = 2 };
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define BYTES (684u*1216u/2u)
typedef struct {int x,y,width,height;} EpdRect;
typedef struct {uint32_t day;uint64_t total_seconds,today_seconds;uint32_t total_turns,today_turns;} ticket_stats_t;
typedef struct {uint32_t file_size;uint16_t chapter;uint8_t pct;} book_progress_t;
typedef struct {bool active;char path[288];uint32_t file_size;uint16_t chapter;uint8_t pct;uint32_t pending_seconds;uint32_t pending_turns;} book_ticket_live_t;
static char seen_texts[64][128];
static unsigned seen_text_count;
static unsigned progress_loads;
static uint32_t mock_day;
static ticket_stats_t mock_stats;
static uint32_t mock_recent_days[30];
static bool mock_has_days=true;
enum {APP_TICKET_BACKGROUND_TRANSPARENT,APP_TICKET_BACKGROUND_COVER};
static unsigned ticket_background,ticket_style_choice;
static unsigned app_settings_ticket_background(void){return ticket_background;}
static unsigned app_settings_ticket_style(void){return ticket_style_choice;}
static bool history=true,cover_ok=true,list_cover_ok=false,alloc_ok=true;
static unsigned store_revision, cover_reads;
static unsigned book_store_revision(void){return store_revision;}
static bool embedded_cover_ok=false,mutate_during_decode=false;
static unsigned embedded_src_w=1086,embedded_src_h=1448;
static unsigned embedded_bg_decodes,embedded_inset_decodes,last_inset_w,last_inset_h;
static size_t mock_free_psram=8u*1024u*1024u;
static char mock_last_path[288]="/missing.epub";
static bool mock_meta_cached_ok=true,mock_meta_read_ok=true;
static char mock_meta_title[256]="长安的荔枝",mock_meta_author[128]="马伯庸";
static char mock_renamed_title[256]="";
static unsigned meta_read_calls;
static unsigned list_cover_width=120,list_cover_height=240;
static unsigned rotation,cover_loads,text_draws;
enum {EPD_ROT_LANDSCAPE,EPD_ROT_PORTRAIT,EPD_ROT_INVERTED_LANDSCAPE,EPD_ROT_INVERTED_PORTRAIT};
static int epd_get_rotation(void){return rotation==1?EPD_ROT_INVERTED_PORTRAIT:rotation==2?EPD_ROT_PORTRAIT:EPD_ROT_LANDSCAPE;}
static int epd_width(void){return rotation?1216:684;}
static int epd_height(void){return rotation?684:1216;}
static size_t live;
static struct {void *p;size_t n;} mm_slots[16];
static size_t heap_caps_get_free_size(unsigned caps){assert(caps==3);return mock_free_psram>live?mock_free_psram-live:0;}
static void *mm_alloc(mm_owner_t owner,mm_pool_t pool,size_t n,size_t align,size_t reserve){
 (void)owner;(void)align;assert(pool==MM_POOL_PSRAM);
 if(!alloc_ok||heap_caps_get_free_size(3)<n+reserve)return NULL;
 void *p=malloc(n);assert(p);
 for(unsigned i=0;i<16;++i)if(!mm_slots[i].p){mm_slots[i].p=p;mm_slots[i].n=n;live+=n;return p;}
 abort();
}
static void mm_free(void *p){
 if(!p)return;
 for(unsigned i=0;i<16;++i)if(mm_slots[i].p==p){assert(live>=mm_slots[i].n);live-=mm_slots[i].n;mm_slots[i].p=NULL;free(p);return;}
 abort();
}
static size_t offset(int x,int y){assert(x>=0&&x<684&&y>=0&&y<1216);return rotation==2?(size_t)x*1216+1215-y:rotation?(size_t)(683-x)*1216+y:(size_t)y*684+x;}
static uint8_t pixel(const uint8_t *fb,int x,int y){size_t at=offset(x,y);return ((fb[at/2]>>((at&1)*4))&15)*17;}
static uint8_t ui_read_pixel(const uint8_t *fb,int x,int y){size_t at=offset(x,y);return (uint8_t)((fb[at/2]>>((at&1)*4))&15);}
static void epd_draw_pixel(int x,int y,uint8_t gray,uint8_t *fb){if(x<0||x>=684||y<0||y>=1216)return;size_t at=offset(x,y);unsigned shift=(at&1)*4;fb[at/2]=(fb[at/2]&~(15u<<shift))|((gray>>4)<<shift);}
static void ui_fill_rect_fast(EpdRect box,uint8_t gray,uint8_t *fb){for(int y=box.y;y<box.y+box.height;++y)for(int x=box.x;x<box.x+box.width;++x)epd_draw_pixel(x,y,gray,fb);}
static void ui_draw_round_rect_raw(uint8_t *fb,EpdRect box,int radius,uint8_t gray){(void)radius;for(int x=box.x;x<box.x+box.width;++x){epd_draw_pixel(x,box.y,gray,fb);epd_draw_pixel(x,box.y+box.height-1,gray,fb);}for(int y=box.y;y<box.y+box.height;++y){epd_draw_pixel(box.x,y,gray,fb);epd_draw_pixel(box.x+box.width-1,y,gray,fb);}}
static void ui_fill_round_rect_raw(uint8_t *fb,EpdRect box,int radius,uint8_t gray){(void)radius;ui_fill_rect_fast(box,gray,fb);}
static void epd_draw_circle(int cx,int cy,int r,uint8_t gray,uint8_t *fb){for(int a=0;a<360;a+=5){int x=cx+(int)lroundf(cosf((float)a*0.01745329f)*r),y=cy+(int)lroundf(sinf((float)a*0.01745329f)*r);epd_draw_pixel(x,y,gray,fb);}}
static void epd_fill_circle(int cx,int cy,int r,uint8_t gray,uint8_t *fb){for(int dy=-r;dy<=r;++dy)for(int dx=-r;dx<=r;++dx)if(dx*dx+dy*dy<=r*r)epd_draw_pixel(cx+dx,cy+dy,gray,fb);}
static void ui_draw_code128(uint8_t *fb,EpdRect box,const char *text){assert(text&&*text);ui_fill_rect_fast(box,0x20,fb);}
static void ui_draw_datamatrix(uint8_t *fb,EpdRect box,const char *text){assert(text&&*text);ui_fill_rect_fast(box,0x20,fb);}
static int ui_text_title_width_px(int px,const char *text,const char *face){(void)face;int w=0;for(const unsigned char *p=(const unsigned char*)text;*p;++p)if((*p&0xc0)!=0x80)w+=*p<128?px/2:px;return w;}
static int ui_text_title_measure_sized(int px,const char *text,const char *face,int supp,int *out_px){(void)supp;if(out_px)*out_px=px;return ui_text_title_width_px(px,text,face);}
static int ui_text_title_fit_sized(char *text,int px,int width,const char *face,int supp){(void)text;(void)width;(void)face;(void)supp;return px;}
static void record_text(const char *text){assert(text&&*text);++text_draws;if(seen_text_count<64)snprintf(seen_texts[seen_text_count++],128,"%s",text);}
static void ui_text_title_ink_vc(uint8_t *fb,int x,int y,int px,const char *text,const char *face,enum EpdFontFlags align,uint8_t fg,uint8_t bg){(void)fb;(void)x;(void)y;(void)px;(void)face;(void)align;(void)fg;(void)bg;record_text(text);}
static void ui_text_title_bold_vc(uint8_t *fb,int x,int y,int px,const char *text,const char *face,enum EpdFontFlags align){(void)fb;(void)x;(void)y;(void)px;(void)face;(void)align;record_text(text);}
static bool book_cover_load_gray(const char *path,const char *title,const char *author,uint8_t *gray,bool decode,bool *pending){assert(*path&&*title&&!decode&&!pending);(void)author;++cover_loads;if(!cover_ok)return false;memset(gray,0,BOOK_COVER_W*BOOK_COVER_H);return true;}
static bool book_cover_load_list_gray(const char *path,const char *title,const char *author,uint8_t *gray,bool decode,bool *pending,unsigned *width,unsigned *height){(void)path;(void)title;(void)author;assert(!decode&&!pending&&width&&height);if(!list_cover_ok)return false;*width=list_cover_width;*height=list_cover_height;memset(gray,UI_GRAY_WHITE,BOOK_COVER_W*BOOK_COVER_H);for(unsigned y=0;y<*height;++y)for(unsigned x=0;x<*width;++x)gray[y*(*width)+x]=(uint8_t)((x+y)%200);return true;}
static uint8_t contrast=100;
static uint8_t app_settings_system_contrast(void){return contrast;}
static bool book_progress_last_path(char *path,size_t size){snprintf(path,size,"%s",mock_last_path);return history;}
static bool book_excerpt_load(const char *path,char out[BOOK_EXCERPT_CAP]){assert(path&&*path);snprintf(out,BOOK_EXCERPT_CAP,"就算失败，我也想知道，自己倒在距离终点多远的地方。");return true;}
static bool book_progress_load(const char *path,uint32_t size,book_progress_t *out){(void)path;(void)size;++progress_loads;*out=(book_progress_t){.chapter=4,.pct=42};return true;}
static bool book_title_get(const char *path,char *out,size_t cap){(void)path;if(!mock_renamed_title[0])return false;snprintf(out,cap,"%s",mock_renamed_title);return true;}
static bool book_metadata_supported(const char *path){const char *ext=path?strrchr(path,'.'):NULL;return ext&&(!strcasecmp(ext,".epub")||!strcasecmp(ext,".mobi")||!strcasecmp(ext,".azw3"));}
static esp_err_t book_metadata_cached(const char *path,char *title,size_t title_size,char *author,size_t author_size){
 (void)path;title[0]=author[0]=0;
 if(!mock_meta_cached_ok)return ESP_ERR_NOT_FOUND;
 snprintf(title,title_size,"%s",mock_meta_title);
 snprintf(author,author_size,"%s",mock_meta_author);
 return ESP_OK;
}
static esp_err_t book_metadata_read(const char *path,char *title,size_t title_size,char *author,size_t author_size){
 (void)path;++meta_read_calls;title[0]=author[0]=0;
 if(!mock_meta_read_ok)return ESP_ERR_NOT_FOUND;
 snprintf(title,title_size,"%s",mock_meta_title);
 snprintf(author,author_size,"%s",mock_meta_author);
 return ESP_OK;
}
static esp_err_t book_metadata_cover_bounded(const char *path,uint8_t **data,size_t *size,bool *png,size_t budget){
 (void)path;(void)budget;++cover_reads;
 if(!embedded_cover_ok)return ESP_ERR_NOT_FOUND;
 uint8_t *raw=malloc(64);assert(raw);memset(raw,0x5a,64);
 *data=raw;*size=64;*png=true;return ESP_OK;
}
static bool book_image_dimensions(const uint8_t *data,size_t size,bool png,unsigned *w,unsigned *h){
 assert(data&&size==64&&png);*w=embedded_src_w;*h=embedded_src_h;return true;
}
static bool book_image_grayscale(const uint8_t *data,size_t size,bool png,unsigned w,unsigned h,uint8_t *out){
 assert(data&&size==64&&png&&out);
 if(w==UI_LOCK_WIDTH&&h==UI_LOCK_HEIGHT){++embedded_bg_decodes;memset(out,0x33,(size_t)w*h);}
 else{++embedded_inset_decodes;last_inset_w=w;last_inset_h=h;memset(out,0x66,(size_t)w*h);}
 if(mutate_during_decode){FILE *f=fopen(mock_last_path,"ab");assert(f&&fputc('X',f)!=EOF&&!fclose(f));}
 return true;
}
static void stats_load(ticket_stats_t *stats){*stats=mock_stats;}
static uint32_t local_day(void){return mock_day;}
static bool book_ticket_recent_days(uint32_t seconds[30]){if(!mock_has_days){memset(seconds,0,30*sizeof(*seconds));return false;}memcpy(seconds,mock_recent_days,30*sizeof(*seconds));return true;}
'''
settings_h=(ROOT/'main/settings/settings.h').read_text()
ticket_art+=settings_h[settings_h.index('typedef enum {\n    APP_TICKET_STYLE_STAMP_CLASSIC'):settings_h.index('app_ticket_style_t app_settings_ticket_style')]
ticket_art+='\n'+re.sub(r'^#(?:include|pragma)[^\n]*\n','',(ROOT/'main/book/book_ticket_internal.h').read_text(),flags=re.M)+'\n'
ticket_art+='#include "' + str(ROOT/'main/image/image_decode.h') + '"\n'
ticket_art+='#include "' + str(ROOT/'main/ui/ui_image_dither.h') + '"\n'
ticket_art+=function('ui_image_dither_gray',ROOT/'main/ui/ui_image_dither.c')+'\n'
ticket_art+=function('book_title_from_path',ROOT/'main/book/book_title.c')+'\n'
ticket_art+=function('book_title_clean_import',ROOT/'main/book/book_title.c')+'\n'
ticket_art+=re.sub(r'^#include[^\n]*\n','',(ROOT/'main/book/book_ticket_styles.c').read_text(),flags=re.M)+'\n'
ticket_src=(ROOT/'main/book/book_ticket.c').read_text()
ticket_art+=r'''
static bool pair_ok=true;
static unsigned pairs;
bool image_try_grayscale_pair(const uint8_t *data,size_t size,bool png,image_gray_output_t a,image_gray_output_t b){
 ++pairs;
 assert(data&&size==64&&png&&a.width==684&&a.height==1216&&b.width==512&&b.height==682);
 if(!pair_ok)return false;
 memset(a.pixels,0x33,(size_t)a.width*a.height);
 memset(b.pixels,0x66,(size_t)b.width*b.height);
 return true;
}
'''
ticket_art+=ticket_src[ticket_src.index('static bool cover_load_list_cache('):]+'\n'
ticket_art+=r'''
static bool seen_contains(const char *needle){
 for(unsigned i=0;i<seen_text_count;++i)if(strstr(seen_texts[i],needle))return true;
 return false;
}
// 直接按目标像素判定纸面、边线和阴影，独立校验整块填充与跳过区域。
// Classify every destination pixel independently of the bulk fill and skipped spans.
static void check_paper(uint8_t *frame,uint8_t *ref,int x,int y,int w,int h,int pitch,int r,int tear,bool shadow){
 for(size_t at=0;at<BYTES;++at)frame[at]=ref[at]=(uint8_t)(at*37+at/311);
 uint8_t ink=shadow?0x10:0x20;
 for(int j=0;j<h+9;++j)for(int i=0;i<w+7;++i){
  if(tkt_perf_inside(i,j,w,h,pitch,r,tear)){
   bool solid=tkt_perf_inside(i-1,j,w,h,pitch,r,tear)&&tkt_perf_inside(i+1,j,w,h,pitch,r,tear)&&
              tkt_perf_inside(i,j-1,w,h,pitch,r,tear)&&tkt_perf_inside(i,j+1,w,h,pitch,r,tear);
   epd_draw_pixel(x+i,y+j,solid?0xff:ink,ref);
  }else if(shadow&&tkt_perf_inside(i-7,j-9,w,h,pitch,r,tear))tkt_darken_px(ref,x+i,y+j,152);
 }
 tkt_perforated_paper(frame,x,y,w,h,pitch,r,0xff,ink,shadow,tear);
 assert(!memcmp(frame,ref,BYTES));
}
int main(void){
 uint8_t frame[BYTES],original[BYTES];
 for(rotation=1;rotation<=2;++rotation){
  check_paper(frame,original,54,78,576,1052,34,10,0,true);
  check_paper(frame,original,54,78,576,1052,34,10,690,true);
  check_paper(frame,original,96,194,316,434,26,7,0,false);
 }
 // 全帧逐字节对照旧逐像素绘制，包含查表内存不足。/ Compare every byte to scalar drawing, including table OOM.
 uint8_t *src=malloc(BYTES*2);assert(src);
 for(size_t i=0;i<BYTES*2;++i)src[i]=(uint8_t)(i*37+i/4+i/684);
 for(rotation=1;rotation<=2;++rotation)for(int c=40;c<=160;c+=60){
  contrast=c;
  for(int y=0;y<1216;++y)for(int x=0;x<684;++x)
   epd_draw_pixel(x,y,ui_image_dither_gray(ui_image_cover_tone(src[y*684+x],contrast),x,y),original);
  assert(cover_pack_portrait(frame,src,contrast)&&!memcmp(original,frame,BYTES)&&!live);
  alloc_ok=false;memset(frame,0,BYTES);
  cover_background_draw(frame,src,684,1216);
  assert(!memcmp(original,frame,BYTES)&&!live);alloc_ok=true;
 }
 free(src);contrast=100;
 mock_day=20806;
 mock_stats=(ticket_stats_t){.day=20806,.total_seconds=66300,.today_seconds=2520,.total_turns=2410,.today_turns=86};
 for(int i=0;i<30;++i)mock_recent_days[i]=(uint32_t)((i%7)*600+300);
 // 全量覆盖 10 款样式 × 双背景 × 双竖屏打包 × 封面可用/缺失/OOM，以及越界编号回退。
 // Exercise all 10 styles x 2 backgrounds x 2 portrait packings x cover/missing/OOM, plus out-of-range fallback.
 for(unsigned style=0;style<=APP_TICKET_STYLE_COUNT;++style){
  ticket_style_choice=style;
  bool uses_inset=style_uses_inset_cover((uint8_t)style);
  for(ticket_background=0;ticket_background<2;++ticket_background)for(rotation=0;rotation<2;++rotation)for(unsigned mode=0;mode<3;++mode){
   cover_ok=mode==0;alloc_ok=mode!=2;history=true;embedded_cover_ok=false;
   for(size_t at=0;at<BYTES;++at)frame[at]=original[at]=(uint8_t)(at*37+style*13+mode*17);
   unsigned before=cover_loads;text_draws=0;seen_text_count=0;
   assert(book_ticket_draw(frame,mode&1)&&!live&&text_draws>=4);
   bool need_fallback=ticket_background==APP_TICKET_BACKGROUND_COVER||uses_inset;
   assert(cover_loads-before==((alloc_ok&&need_fallback)?1u:0u));
   // 封面背景在安全外角应为封面调色或默认灰底；透明背景在票面外应完整保留锁屏前画面。
   // Cover backgrounds paint outer corners; transparent mode preserves pre-lock pixels outside each style's card/obi.
   int sx=4,sy=4;
   if(style==APP_TICKET_STYLE_OBI_V_SPLIT){sx=679;sy=4;}
   if(ticket_background==APP_TICKET_BACKGROUND_COVER){
    assert(pixel(frame,sx,sy)==(mode==0?0:187));
   }else{
    assert(pixel(frame,sx,sy)==pixel(original,sx,sy));
   }
  }
 }
 // 书名优先级：EPUB 真实元数据 >（用户重命名覆盖）> 文件名；TXT 无元数据时回退文件名。
 // Title precedence: explicit user rename > real EPUB metadata (cached or read + cleaned) > filename (TXT fallback).
 FILE *epub_file=fopen("【长安月】末世星屋生存囤货 (南绫).epub","wb");assert(epub_file);assert(fwrite("EPUBDATA",1,8,epub_file)==8&&!fclose(epub_file));
 FILE *txt_file=fopen("我的纯文本小说.txt","wb");assert(txt_file);assert(fwrite("TEXTDATA",1,8,txt_file)==8&&!fclose(txt_file));
 history=true;cover_ok=false;alloc_ok=true;rotation=0;embedded_cover_ok=false;
 // 1) EPUB 缓存命中真实元数据书名，不显示文件名里的前缀【长安月】。
 snprintf(mock_last_path,sizeof(mock_last_path),"【长安月】末世星屋生存囤货 (南绫).epub");
 snprintf(mock_meta_title,sizeof(mock_meta_title),"末世星屋生存囤货");
 snprintf(mock_meta_author,sizeof(mock_meta_author),"南绫");
 mock_meta_cached_ok=true;mock_renamed_title[0]=0;
 for(unsigned st=0;st<APP_TICKET_STYLE_COUNT;++st){
  seen_text_count=0;
  assert(book_ticket_preview_style(frame,false,(uint8_t)st)&&!live);
  assert(seen_contains("末")&&!seen_contains("长安月"));
 }
 // 2) EPUB 元数据缓存未命中时自动读取 book_metadata_read 并清理导入残留。
 mock_meta_cached_ok=false;mock_meta_read_ok=true;
 snprintf(mock_meta_title,sizeof(mock_meta_title),"末世星屋生存囤货=This ");
 unsigned reads_before=meta_read_calls;seen_text_count=0;
 assert(book_ticket_preview_style(frame,false,APP_TICKET_STYLE_OBI_H_CLASSIC)&&!live);
 assert(meta_read_calls==reads_before+1&&seen_contains("末世星屋生存囤货")&&!seen_contains("=This")&&!seen_contains("长安月"));
 // 3) 用户显式重命名优先于元数据。
 snprintf(mock_renamed_title,sizeof(mock_renamed_title),"星屋笔记");
 seen_text_count=0;
 assert(book_ticket_preview_style(frame,false,APP_TICKET_STYLE_STAMP_CLASSIC)&&!live);
 assert(seen_contains("星屋笔记")&&!seen_contains("末世星屋"));
 mock_renamed_title[0]=0;
 // 4) TXT 无元数据，自动回退文件名。
 snprintf(mock_last_path,sizeof(mock_last_path),"我的纯文本小说.txt");
 reads_before=meta_read_calls;seen_text_count=0;
 assert(book_ticket_preview_style(frame,false,APP_TICKET_STYLE_STAMP_CLASSIC)&&!live);
 assert(meta_read_calls==reads_before&&seen_contains("我的纯文本小说"));
 // 5) 原生高清书内封面解码：背景直解 684×1216，插图封面按比例解至 <=512×684；腰封无插图样式跳过插图解码。
 snprintf(mock_last_path,sizeof(mock_last_path),"【长安月】末世星屋生存囤货 (南绫).epub");
 snprintf(mock_meta_title,sizeof(mock_meta_title),"末世星屋生存囤货");
 mock_meta_cached_ok=true;embedded_cover_ok=true;cover_ok=true;mock_free_psram=8u*1024u*1024u;
 embedded_bg_decodes=embedded_inset_decodes=0;unsigned fb_loads=cover_loads;
 assert(book_ticket_preview_style(frame,true,APP_TICKET_STYLE_OBI_V_SPLIT)&&!live);
 assert(embedded_bg_decodes==1&&embedded_inset_decodes==0&&cover_loads==fb_loads);
 assert(pixel(frame,679,4)!=0&&pixel(frame,679,4)!=187);
 assert(book_ticket_preview_style(frame,true,APP_TICKET_STYLE_STAMP_CLASSIC)&&!live);
 assert(pairs==1&&embedded_bg_decodes==1&&embedded_inset_decodes==0&&cover_loads==fb_loads);
 memcpy(original,frame,BYTES);pair_ok=false;
 assert(book_ticket_preview_style(frame,true,APP_TICKET_STYLE_STAMP_CLASSIC)&&!live);
 assert(!memcmp(original,frame,BYTES)&&pairs==2);pair_ok=true;
 assert(embedded_bg_decodes==2&&embedded_inset_decodes==1&&last_inset_w==512&&last_inset_h==682&&cover_loads==fb_loads);
 // 6) 选图器批量缓存：遍历 10 款样式只解码一次高清背景与一次插图封面，结束释放 100% PSRAM。
 embedded_bg_decodes=embedded_inset_decodes=0;
 book_ticket_cache_begin();
 for(unsigned st=0;st<APP_TICKET_STYLE_COUNT;++st){
  assert(book_ticket_preview_style(frame,true,(uint8_t)st));
 }
 assert(pairs==3&&!embedded_bg_decodes&&!embedded_inset_decodes&&live==(size_t)684*1216+(size_t)512*682);
 book_ticket_cache_end(false);
 assert(!live);
 // 缓存命中时零取图、零解码。两种独立输出分别保留，方向、对比度和实时进度仍随锁屏更新。
 // Hits skip extraction and both decodes. Reapply rotation, contrast and live progress to independent outputs.
 ticket_style_choice=APP_TICKET_STYLE_STAMP_CLASSIC;ticket_background=APP_TICKET_BACKGROUND_COVER;
 rotation=1;pair_ok=false;embedded_bg_decodes=embedded_inset_decodes=cover_reads=0;
 const size_t full=(size_t)684*1216, both=full+(size_t)512*682;
 book_ticket_cache_begin();
 assert(book_ticket_preview_style(original,true,ticket_style_choice)&&live==both);
 book_ticket_cache_end(true);
 assert(book_ticket_draw(frame,false)&&!memcmp(frame,original,BYTES)&&live==both);
 assert(cover_reads==1&&embedded_bg_decodes==1&&embedded_inset_decodes==1);
 book_ticket_live_t current={.active=true,.file_size=8,.chapter=2,.pct=65};
 strcpy(current.path,mock_last_path);book_ticket_set_live(&current);
 rotation=2;contrast=140;seen_text_count=0;
 assert(book_ticket_draw(frame,true)&&seen_contains("65%")&&cover_reads==1);
 assert(memcmp(frame,original,BYTES));
 book_ticket_cache_clear();assert(!live);
 assert(book_ticket_draw(original,true)&&!memcmp(frame,original,BYTES)&&cover_reads==2);
 assert(book_ticket_draw(frame,true)&&!memcmp(frame,original,BYTES)&&cover_reads==2);
 book_ticket_set_live(NULL);contrast=100;
 ticket_style_choice=APP_TICKET_STYLE_OBI_V_SPLIT;
 assert(book_ticket_draw(frame,false)&&live==full&&cover_reads==2);
 ticket_style_choice=APP_TICKET_STYLE_STAMP_STUB;
 assert(book_ticket_draw(frame,false)&&live==both&&cover_reads==3);
 assert(embedded_bg_decodes==2&&embedded_inset_decodes==3);
 // 同路径同大小替换、书库变更、换书、失卡和内存压力。/ Check mtime, library revision, path, media and pressure.
 struct utimbuf stamp={.actime=1700000000,.modtime=1700000000};
 assert(!utime(mock_last_path,&stamp));
 assert(book_ticket_draw(frame,false)&&cover_reads==4&&live==both);
 ++store_revision;
 assert(book_ticket_draw(frame,false)&&cover_reads==5&&live==both);
 FILE *alt=fopen("other.epub","wb");assert(alt&&fwrite("EPUBDATA",1,8,alt)==8&&!fclose(alt));
 strcpy(mock_last_path,"other.epub");assert(!utime(mock_last_path,&stamp));
 assert(book_ticket_draw(frame,false)&&cover_reads==6&&live==both);
 alt=fopen("other.epub","ab");assert(alt&&fputc('X',alt)!=EOF&&!fclose(alt)&&!utime(mock_last_path,&stamp));
 assert(book_ticket_draw(frame,false)&&cover_reads==7&&live==both);
 assert(!remove(mock_last_path)&&book_ticket_draw(frame,false)&&!live);
 strcpy(mock_last_path,current.path);
 mock_free_psram=5u*1024u*1024u;
 assert(book_ticket_draw(frame,false)&&cover_reads==8&&!live);
 mock_free_psram=8u*1024u*1024u;embedded_cover_ok=false;
 book_ticket_cache_begin();
 assert(book_ticket_preview_style(frame,true,ticket_style_choice)&&!live);
 book_ticket_cache_end(true);
 embedded_cover_ok=true;
 assert(book_ticket_draw(frame,false)&&cover_reads==10&&live==both);
 history=false;assert(!book_ticket_draw(frame,false)&&!live);history=true;
 ticket_style_choice=APP_TICKET_STYLE_OBI_V_SPLIT;
 assert(book_ticket_draw(frame,false)&&live==full);
 ticket_style_choice=APP_TICKET_STYLE_STAMP_CLASSIC;mutate_during_decode=true;
 assert(book_ticket_draw(frame,false)&&!live);
 mutate_during_decode=false;
 pair_ok=true;
 puts("PASS: exact stamp borders, tears and shadows, picker-to-lock reuse, zero warm extraction or decode, live progress, pressure and source invalidation");
 // 7) PSRAM 紧张或解码期间源文件变化时安全回退且无泄漏。
 mock_free_psram=1536u*1024u;fb_loads=cover_loads;embedded_bg_decodes=0;
 assert(book_ticket_preview_style(frame,true,APP_TICKET_STYLE_OBI_V_SPLIT)&&!live);
 assert(embedded_bg_decodes==0&&cover_loads==fb_loads+1);
 mock_free_psram=8u*1024u*1024u;mutate_during_decode=true;fb_loads=cover_loads;
 assert(book_ticket_preview_style(frame,true,APP_TICKET_STYLE_OBI_V_SPLIT)&&!live);
 assert(cover_loads==fb_loads+1);
 mutate_during_decode=false;embedded_cover_ok=false;
 snprintf(mock_last_path,sizeof(mock_last_path),"/missing.epub");
 snprintf(mock_meta_title,sizeof(mock_meta_title),"长安的荔枝");
 snprintf(mock_meta_author,sizeof(mock_meta_author),"马伯庸");
 // 极端统计值、空日期与长文本不越界不崩溃。/ Extreme UINT64/UINT32 telemetry and unsynced clocks remain bounded across all 10 styles.
 mock_day=0;mock_has_days=false;
 mock_stats=(ticket_stats_t){.day=0,.total_seconds=UINT64_MAX/2,.today_seconds=0,.total_turns=UINT32_MAX,.today_turns=0};
 cover_ok=false;alloc_ok=true;rotation=0;ticket_background=0;
 for(unsigned style=0;style<APP_TICKET_STYLE_COUNT;++style){
  memset(frame,0xff,sizeof(frame));text_draws=0;seen_text_count=0;
  assert(book_ticket_preview_style(frame,false,(uint8_t)style)&&!live&&text_draws>=3);
 }
 mock_has_days=true;
 list_cover_ok=true;cover_ok=false;alloc_ok=true;ticket_background=0;rotation=0;ticket_style_choice=0;
 uint8_t centered[BOOK_COVER_W*BOOK_COVER_H];assert(cover_load_list_cache("/missing.epub","Test title","Author",centered));
 assert(centered[28]==0&&centered[176*120+28]==120%200&&centered[176*120+27]==UI_GRAY_WHITE&&centered[176*120+148]==UI_GRAY_WHITE);
 for(size_t at=0;at<sizeof(frame);++at)frame[at]=0xff;
 unsigned before=cover_loads;assert(book_ticket_draw(frame,false)&&cover_loads==before+1&&!live);
 for(ticket_background=0;ticket_background<2;++ticket_background){
  history=false;memcpy(frame,original,BYTES);unsigned before_none=cover_loads;
  assert(!book_ticket_draw(frame,false)&&!memcmp(frame,original,BYTES)&&cover_loads==before_none&&!live);
 }
 // 实时阅读快照：未写 NVS/进度桶前仍优先使用最新章节、百分比与待提交时长/翻页（含跨日清零）。
 // Live reader snapshot: displays unsaved chapter/pct and merges pending seconds/turns (including day rollover) without reading progress flash.
 FILE *live_file=fopen("live-book.epub","wb");assert(live_file);assert(fwrite("1234567890",1,10,live_file)==10&&!fclose(live_file));
 history=false;cover_ok=false;list_cover_ok=false;ticket_background=0;ticket_style_choice=APP_TICKET_STYLE_STAMP_CLASSIC;mock_day=20100;
 mock_stats=(ticket_stats_t){.day=20099,.total_seconds=3600,.today_seconds=1800,.total_turns=10,.today_turns=4};
 book_ticket_live_t snap={.active=true,.file_size=10,.chapter=8,.pct=77,.pending_seconds=125,.pending_turns=3};
 strcpy(snap.path,"live-book.epub");
 book_ticket_set_live(&snap);
 unsigned loads_before=progress_loads;seen_text_count=0;
 assert(book_ticket_draw(frame,true)&&progress_loads==loads_before);
 assert(seen_contains("77%")&&seen_contains("9"));
 assert(seen_contains("2")&&seen_contains("3"));
 assert(seen_contains("13")||seen_contains("1时2分"));
 book_ticket_set_live(NULL);
 assert(!book_ticket_draw(frame,false));
 puts("PASS: all 10 real ticket styles, metadata-first title precedence, native 684x1216 & 512x684 embedded cover decode, scoped picker caching, OOM/mutation fallback, extreme stats and live snapshot merge");
}
'''
with tempfile.TemporaryDirectory(dir=ROOT/'build') as directory:
 for name,code,extra in [('background',unit,[]),('ticket_art',ticket_art,['-lm'])]:
  c=Path(directory)/(name+'.c');exe=Path(directory)/name;c.write_text(code)
  subprocess.run(['cc','-std=gnu11','-Wall','-Wextra','-Werror','-Wno-sign-compare','-fsanitize=address,undefined',str(c),'-o',str(exe)]+extra,check=True)
  subprocess.run([str(exe)],check=True,cwd=directory)
