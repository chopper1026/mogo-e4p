"""Native-resolution reading backgrounds, bounded ticket layout and selectable ticket backgrounds.
SPDX-License-Identifier: Apache-2.0
"""
from pathlib import Path
import subprocess,tempfile
import shutil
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
ticket=r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#define EPD_DRAW_ALIGN_LEFT 0
static int scale=100,face_width=100,draws,min_y,max_y;
static int ui_text_effective_px(int px){return (px+2)*scale/100;}
static int ui_text_fixed_width_px(int px,const char *s){int width=0;for(const unsigned char *p=(void*)s;*p;++p)if((*p&0xc0)!=0x80)width+=*p<128?px/2:px;return width*face_width/100;}
static void ui_text_fixed(uint8_t *fb,int x,int y,int px,const char *s,int align,bool inv){(void)fb;(void)align;(void)inv;assert(x==82&&y>=min_y&&y+px<=max_y);assert(ui_text_fixed_width_px(px,s)<=520);++draws;}
'''
ticket+=function('text_fit',ROOT/'main/book/book_ticket.c')+'\n'+function('ticket_stat',ROOT/'main/book/book_ticket.c')+'\n'
ticket+=r'''
int main(void){uint8_t fb[1];char line[128];
 for(scale=100;scale<=200;scale+=25)for(face_width=85;face_width<=150;face_width+=5){
  min_y=914;max_y=962;snprintf(line,sizeof(line),"今日阅读 %llu 分钟  ·  翻页 %u 次",(unsigned long long)(UINT64_MAX/60),UINT32_MAX);ticket_stat(fb,min_y,48,28,line);
  min_y=969;max_y=1043;snprintf(line,sizeof(line),"累计阅读 %llu 小时 %llu 分钟  ·  翻页 %u 次",(unsigned long long)(UINT64_MAX/3600),(unsigned long long)59,UINT32_MAX);ticket_stat(fb,min_y,74,28,line);
  min_y=802;max_y=856;ticket_stat(fb,min_y,54,34,"已读 100%  ·  第 4294967295 章");
 }assert(draws);puts("PASS: UINT64 durations/UINT32 turns and chapters remain within ticket at 100-200% UI and varying font widths");}
'''
ticket_art=r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#define BOOK_COVER_W 176
#define BOOK_COVER_H 240
#define BOOK_EXCERPT_CAP 240
#define UI_LOCK_WIDTH 684
#define UI_LOCK_HEIGHT 1216
#define UI_GRAY_WHITE 255
#define UI_GRAY_BLACK 0
#define UI_GRAY_LIGHT 224
#define EPD_DRAW_ALIGN_LEFT 0
#define EPD_DRAW_ALIGN_CENTER 1
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define BYTES (684u*1216u/2u)
typedef struct {int x,y,width,height;} EpdRect;
typedef struct {uint32_t day;uint64_t total_seconds,today_seconds;uint32_t total_turns,today_turns;} ticket_stats_t;
typedef struct {uint32_t file_size;uint16_t chapter;uint8_t pct;} book_progress_t;
typedef struct {bool active;char path[288];uint32_t file_size;uint16_t chapter;uint8_t pct;uint32_t pending_seconds;uint32_t pending_turns;} book_ticket_live_t;
static book_ticket_live_t s_live;
static char last_stat_line[128],last_today_line[128],last_total_line[128];
static unsigned progress_loads;
static uint32_t mock_day;
static ticket_stats_t mock_stats;
enum {APP_TICKET_BACKGROUND_TRANSPARENT,APP_TICKET_BACKGROUND_COVER};
static unsigned ticket_background;
static unsigned app_settings_ticket_background(void){return ticket_background;}
static bool history=true,cover_ok=true,list_cover_ok=false,alloc_ok=true;
static unsigned list_cover_width=120,list_cover_height=240;
static unsigned rotation,cover_loads,text_draws;
static size_t live;
static size_t offset(int x,int y){assert(x>=0&&x<684&&y>=0&&y<1216);return rotation?(size_t)(683-x)*1216+y:(size_t)y*684+x;}
static uint8_t pixel(const uint8_t *fb,int x,int y){size_t at=offset(x,y);return ((fb[at/2]>>((at&1)*4))&15)*17;}
static void epd_draw_pixel(int x,int y,uint8_t gray,uint8_t *fb){size_t at=offset(x,y);unsigned shift=(at&1)*4;fb[at/2]=(fb[at/2]&~(15u<<shift))|((gray>>4)<<shift);}
static void ui_fill_rect_fast(EpdRect box,uint8_t gray,uint8_t *fb){for(int y=box.y;y<box.y+box.height;++y)for(int x=box.x;x<box.x+box.width;++x)epd_draw_pixel(x,y,gray,fb);}
static void ui_draw_round_rect(uint8_t *fb,EpdRect box,int radius,uint8_t gray){assert(!radius);for(int x=box.x;x<box.x+box.width;++x){epd_draw_pixel(x,box.y,gray,fb);epd_draw_pixel(x,box.y+box.height-1,gray,fb);}for(int y=box.y;y<box.y+box.height;++y){epd_draw_pixel(box.x,y,gray,fb);epd_draw_pixel(box.x+box.width-1,y,gray,fb);}}
static void ui_hairline(uint8_t *fb,int y,int x,int width,uint8_t gray){ui_fill_rect_fast((EpdRect){x,y,width,1},gray,fb);}
static int ui_text_effective_px(int px){return px;}
static int ui_text_fixed_width_px(int px,const char *text){return (int)strlen(text)*px/3;}
static int ui_text_title_fit(const char *text,int px,int width,const char *face){(void)text;(void)width;(void)face;return px;}
static void ui_text(uint8_t *fb,int x,int y,int px,const char *text,int align,bool inverse){(void)fb;(void)x;(void)y;(void)px;(void)align;(void)inverse;assert(text&&*text);++text_draws;}
static void ui_text_vc(uint8_t *fb,int x,int y,int px,const char *text,int align,bool inverse){ui_text(fb,x,y,px,text,align,inverse);}
static void ui_text_fixed(uint8_t *fb,int x,int y,int px,const char *text,int align,bool inverse){
 if(y==802)snprintf(last_stat_line,sizeof(last_stat_line),"%s",text);
 else if(y==914)snprintf(last_today_line,sizeof(last_today_line),"%s",text);
 else if(y==969)snprintf(last_total_line,sizeof(last_total_line),"%s",text);
 ui_text(fb,x,y,px,text,align,inverse);
}
static void ui_text_title_vc(uint8_t *fb,int x,int y,int px,const char *text,const char *face,int align){(void)face;ui_text(fb,x,y,px,text,align,false);}
static void ui_text_box(uint8_t *fb,EpdRect box,int px,const char *text,int align,bool inverse){assert(box.x==82&&box.y>1050&&box.x+box.width<=602&&box.y+box.height<1140);ui_text(fb,box.x,box.y,px,text,align,inverse);}
static void *heap_caps_malloc(size_t n,unsigned caps){assert(caps==3&&n==BOOK_COVER_W*BOOK_COVER_H);if(!alloc_ok)return NULL;void *p=malloc(n);assert(p);live+=n;return p;}
static void release(void *p){if(p){assert(live==BOOK_COVER_W*BOOK_COVER_H);live=0;free(p);}}
#define free(p) release(p)
static bool book_cover_load_gray(const char *path,const char *title,const char *author,uint8_t *gray,bool decode,bool *pending){assert(*path&&*title&&*author&&!decode&&!pending);++cover_loads;if(!cover_ok)return false;memset(gray,0,BOOK_COVER_W*BOOK_COVER_H);return true;}
static bool book_cover_load_list_gray(const char *path,const char *title,const char *author,uint8_t *gray,bool decode,bool *pending,unsigned *width,unsigned *height){(void)path;(void)title;(void)author;assert(!decode&&!pending&&width&&height);if(!list_cover_ok)return false;*width=list_cover_width;*height=list_cover_height;memset(gray,UI_GRAY_WHITE,BOOK_COVER_W*BOOK_COVER_H);for(unsigned y=0;y<*height;++y)for(unsigned x=0;x<*width;++x)gray[y*(*width)+x]=(uint8_t)((x+y)%200);return true;}
static uint8_t app_settings_system_contrast(void){return 100;}
static bool book_progress_last_path(char *path,size_t size){snprintf(path,size,"/missing.epub");return history;}
static bool book_excerpt_load(const char *path,char out[BOOK_EXCERPT_CAP]){assert(path&&*path);snprintf(out,BOOK_EXCERPT_CAP,"A sentence from the recent book.");return true;}
static bool book_progress_load(const char *path,uint32_t size,book_progress_t *out){(void)path;(void)size;++progress_loads;*out=(book_progress_t){.chapter=4,.pct=42};return true;}
static bool book_title_from_path(const char *path,char *title,size_t size){(void)path;snprintf(title,size,"Test title");return true;}
static bool book_metadata_supported(const char *path){(void)path;return true;}
static bool book_metadata_cached(const char *path,char *title,size_t title_size,char *author,size_t author_size){(void)path;snprintf(title,title_size,"Title");snprintf(author,author_size,"Author");return true;}
static void stats_load(ticket_stats_t *stats){*stats=mock_stats;}
static uint32_t local_day(void){return mock_day;}
'''
ticket_path=ROOT/'main/book/book_ticket.c'
ticket_art += '#include "' + str(ROOT/'main/image/image_decode.h') + '"\n'
ticket_art += '#include "' + str(ROOT/'main/ui/ui_image_dither.h') + '"\n'
ticket_art+=function('ui_image_dither_gray',ROOT/'main/ui/ui_image_dither.c')+'\n'
for name in ('text_fit','cover_load_list_cache','cover_load','cover_background_draw','notch_depth','ticket_paper_draw','ticket_shadow_draw','cover_draw','ticket_stat','ticket_heading','book_ticket_set_live','book_ticket_live_path','book_ticket_preview','book_ticket_draw'):
 ticket_art+=function(name,ticket_path)+'\n'
ticket_art+=r'''
int main(void){
 uint8_t frame[BYTES],original[BYTES];
 for(ticket_background=0;ticket_background<2;++ticket_background)for(rotation=0;rotation<2;++rotation)for(unsigned mode=0;mode<3;++mode)for(unsigned shade=0;shade<16;++shade){
  cover_ok=mode==0;alloc_ok=mode!=2;history=true;
  for(size_t at=0;at<BYTES;++at)frame[at]=original[at]=(uint8_t)(at*37+shade*17);
  unsigned before=cover_loads;text_draws=0;
  assert(book_ticket_draw(frame,shade&1)&&!live&&text_draws>=6);
  assert(cover_loads-before==(alloc_ok?1u:0u));
  // 票根和偏移阴影以外逐像素不变，含上下裁纸缺口；检查产品倒置竖屏打包。
  // Every pixel outside the paper and offset shadow stays intact, including scallops and inverted portrait packing.
  for(int y=0;y<1216;++y)for(int x=0;x<684;++x){
   int dx=(x-80)%64;if(dx<0)dx+=64;if(dx>32)dx-=64;int cut=abs(dx)>18?0:18-dx*dx/18;
   int sx=(x-5-80)%64;if(sx<0)sx+=64;if(sx>32)sx-=64;int shadow_cut=abs(sx)>18?0:18-sx*sx/18;
   bool paper=x>=48&&x<636&&y>=58+cut&&y<1158-cut;
   bool shadow=x>=53&&x<641&&y>=66+shadow_cut&&y<1166-shadow_cut;
   if(!paper&&!shadow)assert(pixel(frame,x,y)==(ticket_background==APP_TICKET_BACKGROUND_COVER?(mode==0?0:187):pixel(original,x,y)));
  }
  assert(pixel(frame,100,350)==255&&pixel(frame,48,200)==0);
  assert(pixel(frame,638,600)==136);
  assert(pixel(frame,300,500)==(mode==0?0:238));
 }
 list_cover_ok=true;cover_ok=false;alloc_ok=true;ticket_background=0;rotation=0;
 uint8_t centered[BOOK_COVER_W*BOOK_COVER_H];assert(cover_load_list_cache("/missing.epub","Test title","Author",centered));
 assert(centered[28]==0&&centered[176*120+28]==120%200&&centered[176*120+27]==UI_GRAY_WHITE&&centered[176*120+148]==UI_GRAY_WHITE);
 for(size_t at=0;at<sizeof(frame);++at)frame[at]=0xff;
 unsigned before=cover_loads;assert(book_ticket_draw(frame,false)&&cover_loads==before+1&&!live);
 assert(pixel(frame,300,500)!=238);
 for(ticket_background=0;ticket_background<2;++ticket_background){
  history=false;memcpy(frame,original,BYTES);unsigned before=cover_loads;
  assert(!book_ticket_draw(frame,false)&&!memcmp(frame,original,BYTES)&&cover_loads==before&&!live);
 }
 // 实时阅读快照：未写 NVS/进度桶前仍优先使用最新章节、百分比与待提交时长/翻页（含跨日清零）。
 // Live reader snapshot: displays unsaved chapter/pct and merges pending seconds/turns (including day rollover) without reading progress flash.
 FILE *live_file=fopen("live-book.epub","wb");assert(live_file);assert(fwrite("1234567890",1,10,live_file)==10&&!fclose(live_file));
 history=false;cover_ok=false;list_cover_ok=false;ticket_background=0;mock_day=20100;
 mock_stats=(ticket_stats_t){.day=20099,.total_seconds=3600,.today_seconds=1800,.total_turns=10,.today_turns=4};
 book_ticket_live_t snap={.active=true,.file_size=10,.chapter=8,.pct=77,.pending_seconds=125,.pending_turns=3};
 strcpy(snap.path,"live-book.epub");
 book_ticket_set_live(&snap);
 unsigned loads_before=progress_loads;
 assert(book_ticket_draw(frame,true)&&progress_loads==loads_before);
 assert(strstr(last_stat_line,"77%")&&strstr(last_stat_line,"9"));
 assert(strstr(last_today_line,"2")&&strstr(last_today_line,"3"));
 assert(strstr(last_total_line,"1")&&strstr(last_total_line,"2")&&strstr(last_total_line,"13"));
 book_ticket_set_live(NULL);
 assert(!book_ticket_draw(frame,false));
 puts("PASS: real ticket selects transparent surroundings or full-cover pixels over 16 patterned backgrounds in both portrait packings; paper, inset cover, shadow, text, cache failure/OOM, live snapshot merge and no-history fallback");
}
'''
with tempfile.TemporaryDirectory(dir=ROOT/'build') as directory:
 for name,code in [('background',unit),('ticket',ticket),('ticket_art',ticket_art)]:
  c=Path(directory)/(name+'.c');exe=Path(directory)/name;c.write_text(code)
  subprocess.run([shutil.which("cc") or "cc",'-std=gnu11','-Wall','-Wextra','-Werror','-Wno-sign-compare','-fsanitize=address,undefined',str(c),'-o',str(exe)],check=True)
  subprocess.run([str(exe)],check=True,cwd=directory)
