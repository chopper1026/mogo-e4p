/*
 * 首次无卡启动后插卡应可挂载；拔出已挂载卡仍须显式重挂。
 * A first insertion after empty boot mounts; removal of a mounted card still requires explicit remount.
 */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "esp_vfs_fat.h"
#include "freertos/task.h"

static bool test_present, test_exfat, test_raw_error;
static bool detect_failure;
static int mount_calls, unmount_calls, test_fail_above_khz;
static esp_err_t test_mount_error = ESP_ERR_TIMEOUT;
static int clock_history[64], delays;
static uint64_t test_total=1024*512,test_free=768*512;
static esp_err_t test_info_error=ESP_OK;
static unsigned space_calls, invalidations, fat_reads, fail_read;
static bool fat_locked, remove_during_scan;
static bool log_available, log_gate_blocked;
bool device_power_batt_log_storage(bool available, uint32_t timeout_ms) {
    assert(timeout_ms == 2000);
    if (log_gate_blocked) return false;
    log_available = available;
    return true;
}
bool test_dma_internal = true;
static int64_t mock_us;

int64_t esp_timer_get_time(void) { return mock_us; }

static sdmmc_card_t test_card = {
    .cid.name = "TEST64G", .csd.capacity = 1024, .csd.sector_size = 512,
};

#define mkdir(path, mode) (0)
#include "../components/board_support/board_sd.c"
#undef mkdir

static FATFS test_fat={.free_clst=1};
BYTE ff_diskio_get_pdrv_card(const sdmmc_card_t *c){assert(c==&test_card);return 0;}
static int test_book_dirs;
static bool test_book_readdir_fails;
FRESULT f_opendir(FF_DIR *root,const char *path){
    root->books=!strcmp(path,"0:/books");
    if(!root->books && strcmp(path,"0:"))return FR_DISK_ERR;
    if(root->books)++test_book_dirs;
    root->obj.fs=&test_fat;root->next=0;return FR_OK;
}
FRESULT f_closedir(FF_DIR *root){
    assert(root->obj.fs==&test_fat);
    if(root->books){assert(test_book_dirs>0);--test_book_dirs;}
    return FR_OK;
}
FRESULT f_readdir(FF_DIR *root,FILINFO *info){
    assert(root->books && root->obj.fs==&test_fat);
    if(test_book_readdir_fails)return FR_DISK_ERR;
    const uint16_t date=((2026-1980)<<9)|(11<<5)|30, time=(14<<11)|(23<<5)|17;
    switch(root->next++){
        case 0: *info=(FILINFO){.fname="样书.epub",.fsize=1048576,.fdate=date,.ftime=time};break;
        case 1: *info=(FILINFO){.fname="hidden",.fattrib=AM_DIR|AM_HID};break;
        case 2: *info=(FILINFO){.fname="system.epub",.fattrib=AM_SYS};break;
        default: *info=(FILINFO){0};break;
    }
    return FR_OK;
}

static void test_dir_metadata(void){
    board_sd_dir_t *dir=NULL;
    assert(board_sd_dir_open("/flash/books",&dir)==ESP_ERR_INVALID_ARG && !dir);
    assert(board_sd_dir_open("/sdcard/unreadable",&dir)==ESP_FAIL && !dir);
    assert(board_sd_dir_open("/sdcard/books",&dir)==ESP_OK && test_book_dirs==1);
    board_sd_dir_entry_t entry;
    struct tm local={.tm_year=126,.tm_mon=10,.tm_mday=30,.tm_hour=14,.tm_min=23,.tm_sec=34,.tm_isdst=-1};
    assert(board_sd_dir_read(dir,&entry)==ESP_OK && !strcmp(entry.name,"样书.epub"));
    assert(entry.size==1048576 && entry.modified==mktime(&local) && !entry.hidden && !entry.directory);
    assert(board_sd_dir_read(dir,&entry)==ESP_OK && !strcmp(entry.name,"hidden") && entry.hidden && entry.directory);
    assert(board_sd_dir_read(dir,&entry)==ESP_OK && !strcmp(entry.name,"system.epub") && entry.hidden && !entry.directory);
    assert(board_sd_dir_read(dir,&entry)==ESP_OK && !entry.name);
    test_book_readdir_fails=true;
    assert(board_sd_dir_read(dir,&entry)==ESP_FAIL);
    test_book_readdir_fails=false;
    board_sd_dir_close(dir);
    assert(!test_book_dirs);
}
int ff_mutex_take(int drive){assert(drive==0&&!fat_locked);fat_locked=true;return 1;}
void ff_mutex_give(int drive){
    assert(drive==0 && fat_locked);
    fat_locked=false;
    if (test_fat.free_clst==UINT32_MAX) ++invalidations;
}
esp_err_t test_host_init(void){return ESP_OK;}
esp_err_t test_host_deinit(void){return ESP_OK;}
esp_err_t sdmmc_host_init(void){return ESP_OK;}
esp_err_t sdmmc_host_deinit(void){return ESP_OK;}
bool sdmmc_host_check_buffer_alignment(int slot,const void *buffer,size_t size){
    (void)slot;
    return ((uintptr_t)buffer % 64) == 0 && size % 4 == 0;
}
esp_err_t sdmmc_host_init_slot(int slot,const sdmmc_slot_config_t *config){(void)slot;(void)config;return ESP_OK;}
esp_err_t sdmmc_card_init(const sdmmc_host_t *host,sdmmc_card_t *out){(void)host;*out=test_card;return test_raw_error?ESP_ERR_TIMEOUT:ESP_OK;}
esp_err_t sdmmc_read_sectors(sdmmc_card_t *c,void *buffer,size_t start,size_t count){
    if (c == &test_card) {
        assert(fat_locked && buffer == sd_dma_relay && count && count <= 8);
        assert(start >= test_fat.fatbase && start + count <= test_fat.fatbase + test_fat.fsize);
        if (++fat_reads == fail_read) return ESP_ERR_TIMEOUT;
        if (remove_during_scan) {
            remove_during_scan = false;
            assert(board_sd_sync()==ESP_ERR_NOT_FINISHED && board_sd_is_mounted());
            test_present=false;
            board_sd_info_t snapshot;
            for (int i=0;i<3;++i) {
                mock_us+=60000;
                (void)board_sd_get_info(&snapshot);
            }
            assert(!snapshot.mounted);
            return ESP_ERR_TIMEOUT;
        }
        memset(buffer, 0, count * 512);
        return ESP_OK;
    }
    assert(count==1);
    if(test_raw_error)return ESP_ERR_TIMEOUT;
    memset(buffer,0x5a,512);
    if(test_exfat)memcpy((char*)buffer+3,"EXFAT   ",8);
    return ESP_OK;
}
bool board_sd_present(void) { return test_present; }
// 宿主按「有 CD 脚」跑：软件卡检测的任务与 CMD13 不进入这些用例。
// The host pretends the board has a CD pin, so the soft-detect task and CMD13 stay out of these cases.
bool board_sd_has_cd(void) { return true; }
esp_err_t sdmmc_get_status(sdmmc_card_t *c) { (void)c; return ESP_OK; }
esp_err_t board_sd_detect(bool* present) {
    if (detect_failure) return ESP_ERR_TIMEOUT;
    *present = test_present;
    return ESP_OK;
}
const char* esp_err_to_name(esp_err_t err) { (void)err; return "test"; }
BaseType_t xTaskCreate(void (*fn)(void*), const char* name, int stack,
                       void* arg, int priority, void* handle) {
    (void)name; (void)stack; (void)priority; (void)handle;
    fn(arg);
    return pdPASS;
}
static bool paused;
static bool pause_after_one_batch(void) { return !paused && fat_reads == 3; }
void vTaskDelay(int ticks) {
    if (ticks == 1) {
        assert(!fat_locked && !paused && test_fat.free_clst == UINT32_MAX);
        assert(board_sd_is_mounted() && board_sd_sync() == ESP_ERR_NOT_FINISHED);
        paused = true;
        return;
    }
    assert(ticks == 250);
    ++delays;
}
void vTaskDelete(void* handle) { (void)handle; }
esp_err_t esp_vfs_fat_sdmmc_mount(const char* path, const sdmmc_host_t* host,
                                  const sdmmc_slot_config_t* slot,
                                  const esp_vfs_fat_sdmmc_mount_config_t* config,
                                  sdmmc_card_t** out) {
    (void)path; (void)slot; (void)config;
    assert(host->dma_aligned_buffer && (uintptr_t)host->dma_aligned_buffer % 64 == 0);
    assert(host->unaligned_multi_block_rw_max_chunk_size == 8);
    assert(host->check_buffer_alignment(host->slot,host->dma_aligned_buffer,512));
    assert(!host->check_buffer_alignment(host->slot,(char *)host->dma_aligned_buffer+1,512));
    assert(!host->check_buffer_alignment(host->slot,host->dma_aligned_buffer,511));
    test_dma_internal=false;
    assert(!host->check_buffer_alignment(host->slot,host->dma_aligned_buffer,512));
    test_dma_internal=true;
    assert(mount_calls < 64);
    clock_history[mount_calls++] = host->max_freq_khz;
    assert(test_present);
    assert(!config->format_if_mount_failed);
    if(test_fail_above_khz && host->max_freq_khz > test_fail_above_khz){*out=NULL;return test_mount_error;}
    *out = &test_card;
    return ESP_OK;
}
esp_err_t esp_vfs_fat_sdcard_unmount(const char* path, sdmmc_card_t* mounted) {
    (void)path;
    assert(!log_available);
    assert(mounted == &test_card);
    ++unmount_calls;
    return ESP_OK;
}
esp_err_t esp_vfs_fat_sdcard_format(const char* path, sdmmc_card_t* mounted) {
    (void)path; (void)mounted;
    assert(!log_available);
    return ESP_OK;
}
esp_err_t esp_vfs_fat_info(const char* path, uint64_t* total, uint64_t* free_bytes) {
    (void)path;
    ++space_calls;
    assert(!fat_locked);
    // 模拟真实 f_getfree：作废 FSInfo 后扫描，后续直接复用随写入变化的计数。
    // Like f_getfree, unknown FSInfo scans once; later counts follow allocation changes.
    if (test_fat.fs_type==FS_FAT32) {
        assert(test_fat.free_clst <= test_fat.n_fatent-2);
        *total=(uint64_t)(test_fat.n_fatent-2)*test_fat.csize*512;
        *free_bytes=(uint64_t)test_fat.free_clst*test_fat.csize*512;
        return ESP_OK;
    }
    if (test_fat.free_clst==UINT32_MAX) test_fat.free_clst=123;
    *total=test_total;*free_bytes=test_free;
    return test_info_error;
}

static void test_lazy_fat32(void) {
    // 256 GiB 卡中的独立分区，末扇区有填充。窗口中一个已分配簇，另一个仅高四位非零。
    // A partition on a 256 GiB card ends with padding. One dirty allocation and one reserved high nibble.
    uint8_t window[512] = {1,0,0,0,0,0,0,0xf0};
    const uint32_t clusters = 7800000, sectors = (clusters + 2 + 127) / 128;
    const uint64_t cluster = 32768;
    test_fat=(FATFS){.fs_type=FS_FAT32,.n_fatent=clusters+2,.csize=64,.fatbase=64,.fsize=sectors,
        .last_clst=clusters,.free_clst=1,.wflag=1,.winsect=65,.win=window};
    board_sd_info_t info;
    unsigned before = space_calls;
    assert(board_sd_remount()==ESP_ERR_NOT_FINISHED);
    assert(board_sd_get_info(&info)==ESP_OK && info.mounted && !info.space_valid &&
           info.space_error==ESP_ERR_NOT_FINISHED && !info.free_bytes && info.capacity_bytes==256ull*1024*1024*1024);
    assert(space_calls==before && !fat_reads && test_fat.free_clst==UINT32_MAX);
    assert(board_sd_has_space(cluster*100) && fat_reads==2 && space_calls==before);
    assert(board_sd_get_info(&info)==ESP_OK && !info.space_valid && !test_fat.fsi_flag);
    // 扫到表尾后接到翻页，必须交还卷锁，再次读表尾及表头，不采用原部分计数。
    // Interrupt at the FAT tail, release the lock and re-read both tail and head without carrying partial counts.
    assert(board_sd_has_space_pausable(cluster*100, pause_after_one_batch));
    assert(paused && fat_reads==5 && !fat_locked && space_calls==before && test_fat.free_clst==UINT32_MAX);
    fail_read=fat_reads+2;
    assert(board_sd_refresh_space()==ESP_ERR_TIMEOUT && !fat_locked && test_fat.free_clst==UINT32_MAX);
    assert(board_sd_get_info(&info)==ESP_OK && info.mounted && !info.space_valid && info.space_error==ESP_ERR_TIMEOUT);
    fail_read=fat_reads=0;
    assert(board_sd_free_bytes()==(clusters-1)*cluster);
    assert(fat_reads==(sectors+7)/8 && test_fat.fsi_flag==1);
    assert(board_sd_get_info(&info)==ESP_OK && info.space_valid && info.filesystem_bytes==clusters*cluster);
    test_fat.free_clst=1;
    assert(board_sd_has_space(cluster) && !board_sd_has_space(cluster+1) && fat_reads==(sectors+7)/8);
    // 满卡检查必须覆盖绕回后的全部扇区；读卡中拔卡不能重新发布旧快照。
    // An insufficient-space check must wrap through every sector. Removal must not republish a stale snapshot.
    assert(board_sd_remount()==ESP_ERR_NOT_FINISHED);
    assert(!board_sd_has_space(clusters*cluster));
    assert(board_sd_get_info(&info)==ESP_OK && info.space_valid && info.free_bytes==(clusters-1)*cluster);
    assert(board_sd_remount()==ESP_ERR_NOT_FINISHED);
    remove_during_scan=true;
    assert(board_sd_refresh_space()==ESP_ERR_NOT_FOUND && !fat_locked);
    assert(board_sd_get_info(&info)==ESP_ERR_NOT_FOUND && !info.mounted && !info.space_valid);
    test_present=true;
    test_fat=(FATFS){.free_clst=1};
}

int main(void) {
    board_sd_info_t info = {0};
    assert(board_sd_start_probe() == ESP_ERR_NOT_FOUND);
    assert(board_sd_get_info(&info) == ESP_ERR_NOT_FOUND);
    assert(!info.present && !info.mounted && mount_calls == 0);

    test_present = true;
    assert(board_sd_get_info(&info) == ESP_ERR_INVALID_STATE);
    assert(info.present && !info.mounted);
    assert(board_sd_start_probe() == ESP_ERR_NOT_FINISHED);
    assert(board_sd_get_info(&info) == ESP_OK);
    assert(info.present && info.mounted && mount_calls == 1);
    bool hidden=false;
    assert(board_sd_path_hidden("/flash/books/a.epub",&hidden)==ESP_ERR_INVALID_ARG);
    mock_fat_attributes=AM_HID;assert(!board_sd_path_hidden("/sdcard/books/a.epub",&hidden) && hidden);
    mock_fat_attributes=AM_SYS;assert(!board_sd_path_hidden("/sdcard/books/a.epub",&hidden) && hidden);
    mock_fat_attributes=0;assert(!board_sd_path_hidden("/sdcard/books/a.epub",&hidden) && !hidden);
    test_dir_metadata();
    assert(log_available);
    log_gate_blocked = true;
    assert(close_card() == ESP_ERR_TIMEOUT && unmount_calls == 0);
    assert(board_sd_get_info(&info) == ESP_OK && info.mounted);
    assert(board_sd_format() == ESP_ERR_TIMEOUT && unmount_calls == 0);
    log_gate_blocked = false;

    detect_failure = true;
    assert(board_sd_get_info(&info) == ESP_OK && info.mounted && info.capacity_bytes);
    assert(board_sd_start_probe() == ESP_OK && mount_calls == 1);
    detect_failure = false;

    // 一次 CD 读错不能判掉卡，连续确认才失效。
    // One bad CD read must not drop the card; a sustained absence does.
    test_present = false;
    mock_us += 60000;
    assert(board_sd_get_info(&info) == ESP_OK && info.mounted);
    mock_us += 60000;
    assert(board_sd_get_info(&info) == ESP_OK && info.mounted);
    mock_us += 60000;
    assert(board_sd_get_info(&info) == ESP_ERR_NOT_FOUND);
    test_present = true;
    assert(board_sd_start_probe() == ESP_ERR_INVALID_STATE);
    assert(board_sd_remount() == ESP_ERR_NOT_FINISHED);
    assert(board_sd_get_info(&info) == ESP_OK);
    assert(info.mounted && mount_calls == 2 && unmount_calls == 1);
    test_card.csd.capacity = 536870912u; // 256 GiB / 512 byte sectors, exceeds 32-bit byte range.
    test_fail_above_khz=10000;
    assert(board_sd_remount()==ESP_ERR_NOT_FINISHED);
    assert(board_sd_get_info(&info)==ESP_OK&&info.mounted);
    assert(info.capacity_bytes==256ull*1024*1024*1024);
    assert(mount_calls==6 && delays==3);
    assert(clock_history[2]==40000 && clock_history[3]==40000 && clock_history[4]==20000 && clock_history[5]==10000);

    // CMD6 忙不能终止降速；默认频率跳过高速切换。/ CMD6 busy must fall back; default speed skips HS negotiation.
    test_mount_error=ESP_ERR_INVALID_STATE;
    test_fail_above_khz=20000;
    assert(board_sd_remount()==ESP_ERR_NOT_FINISHED);
    assert(board_sd_get_info(&info)==ESP_OK && info.mounted && mount_calls==9);
    assert(clock_history[6]==40000 && clock_history[7]==40000 && clock_history[8]==20000);

    // 资源错误立即失败，初始化失败不建议格式化。/ Resource errors fail immediately; init failures never suggest format.
    test_mount_error=ESP_ERR_NO_MEM;
    test_fail_above_khz=1;
    int before=mount_calls, previous_delays=delays;
    assert(board_sd_remount()==ESP_ERR_NOT_FINISHED);
    assert(board_sd_get_info(&info)==ESP_ERR_NO_MEM && !info.mounted && !info.needs_format);
    assert(mount_calls==before+1 && delays==previous_delays);
    test_mount_error=ESP_ERR_INVALID_STATE;
    before=mount_calls;
    assert(board_sd_remount()==ESP_ERR_NOT_FINISHED);
    assert(board_sd_get_info(&info)==ESP_ERR_INVALID_STATE && !info.needs_format);
    assert(mount_calls==before+4 && delays==previous_delays+3);
    test_mount_error=ESP_FAIL;
    assert(board_sd_remount()==ESP_ERR_NOT_FINISHED);
    assert(board_sd_get_info(&info)==ESP_FAIL && !info.needs_format);

    test_exfat=true;
    assert(board_sd_remount()==ESP_ERR_NOT_FINISHED);
    assert(board_sd_get_info(&info)==ESP_FAIL && info.needs_format);
    test_raw_error=true;
    assert(board_sd_remount()==ESP_ERR_NOT_FINISHED);
    assert(board_sd_get_info(&info)==ESP_FAIL && !info.needs_format);
    test_raw_error=test_exfat=false;

    // CD 通信未知时仍尝试实际挂载，不能假设拔卡。/ Unknown CD still permits an actual mount, not assumed removal.
    detect_failure=true;
    test_fail_above_khz=0;
    assert(board_sd_remount()==ESP_ERR_NOT_FINISHED);
    assert(board_sd_get_info(&info)==ESP_OK && info.mounted && info.present);
    detect_failure=false;
    assert(board_sd_get_info(&info)==ESP_OK && info.mounted);
    assert(!info.space_valid && !space_calls && !fat_reads && info.space_error==ESP_ERR_NOT_FINISHED);
    test_lazy_fat32();
    assert(board_sd_remount()==ESP_ERR_NOT_FINISHED);
    assert(board_sd_refresh_space()==ESP_OK && board_sd_get_info(&info)==ESP_OK);
    assert(info.space_valid && info.filesystem_bytes==test_total && info.free_bytes==test_free);
    assert(invalidations>0);
    // 多分区卡只统计挂载分区；256GiB卡不能截断，挂载状态与统计错误独立。
    test_total=128ull*1024*1024*1024; test_free=100ull*1024*1024*1024;
    unsigned before_space=space_calls;
    assert(board_sd_refresh_space()==ESP_OK && space_calls==before_space+1);
    assert(board_sd_get_info(&info)==ESP_OK && info.capacity_bytes==256ull*1024*1024*1024 &&
           info.filesystem_bytes==test_total && info.filesystem_bytes-info.free_bytes==28ull*1024*1024*1024);
    test_free-=512*1024;
    assert(board_sd_refresh_space()==ESP_OK);
    assert(board_sd_get_info(&info)==ESP_OK&&info.free_bytes==test_free);
    test_info_error=ESP_FAIL;
    assert(board_sd_refresh_space()==ESP_FAIL);
    assert(board_sd_get_info(&info)==ESP_OK&&info.mounted&&!info.space_valid&&info.space_error==ESP_FAIL&&info.free_bytes==0);
    test_info_error=ESP_OK;test_free=test_total+1;
    assert(board_sd_refresh_space()==ESP_FAIL);
    assert(board_sd_get_info(&info)==ESP_OK&&!info.space_valid);
    test_free=0;
    assert(board_sd_refresh_space()==ESP_OK);
    assert(board_sd_get_info(&info)==ESP_OK&&info.space_valid&&info.free_bytes==0);
    // 连续确认后才判掉卡；之前空间统计仍走已挂载的卡。
    // The card drops only after sustained confirmation; until then space still reads as mounted.
    test_present=false;before_space=space_calls;
    mock_us+=60000;
    assert(board_sd_refresh_space()==ESP_OK&&space_calls==before_space+1);
    mock_us+=60000;
    assert(board_sd_refresh_space()==ESP_OK&&space_calls==before_space+2);
    mock_us+=60000;
    assert(board_sd_refresh_space()==ESP_ERR_NOT_FOUND&&space_calls==before_space+2);
    assert(board_sd_get_info(&info)==ESP_ERR_NOT_FOUND&&!info.mounted&&!info.space_valid);
    puts("sd_probe: empty boot/insertion, checked CD, bounded settle/fallback, CMD6 busy, OOM, no format suggestion, 256 GiB passed");
    return 0;
}
