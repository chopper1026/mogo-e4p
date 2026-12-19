/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define FF_FS_REENTRANT 1
typedef enum { FR_OK, FR_DISK_ERR } FRESULT;
#define AM_HID 2
#define AM_SYS 4
#define AM_DIR 16
typedef struct { uint8_t fattrib; uint64_t fsize; uint16_t fdate, ftime; char fname[64]; } FILINFO;
static uint8_t mock_fat_attributes;
static inline int f_stat(const char *path, FILINFO *info) { (void)path; info->fattrib=mock_fat_attributes; return FR_OK; }
typedef uint8_t BYTE;
#define FS_FAT32 3
typedef struct {
    uint32_t free_clst, last_clst, n_fatent, fsize, fatbase, winsect;
    BYTE ldrv, fs_type, csize, wflag, fsi_flag;
    BYTE *win;
} FATFS;
typedef struct {struct {FATFS *fs;}obj; unsigned next; bool books;} FF_DIR;
FRESULT f_opendir(FF_DIR *root,const char *path);
FRESULT f_closedir(FF_DIR *root);
FRESULT f_readdir(FF_DIR *root,FILINFO *info);
int ff_mutex_take(int drive);
void ff_mutex_give(int drive);
// 生命周期夹具只需要 ASCII；路径大小写专项另测 FatFs 的多字节映射。
// The lifecycle fixture needs ASCII only; dedicated path tests cover multibyte FatFs mappings.
static inline uint32_t ff_wtoupper(uint32_t cp) {
    return cp >= 'a' && cp <= 'z' ? cp - ('a' - 'A') : cp;
}
