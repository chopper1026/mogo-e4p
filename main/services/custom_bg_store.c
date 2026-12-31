// 个人相册与官网缓存分开，名称不参与路径。/ Keep albums apart from cloud caches and names out of paths.
#include "custom_bg_store.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

#ifndef CUSTOM_BG_ROOT
#define CUSTOM_BG_ROOT "/sdcard/.readpico"
#endif
#define BASE CUSTOM_BG_ROOT "/custom-backgrounds"
#define MAGIC 0x31474243u

static const char *folder(bool nav) { return nav ? BASE "/nav" : BASE "/header"; }

static bool valid_id(const char *id) {
    return id && strnlen(id, 17) == 16 && strspn(id, "0123456789abcdef") == 16;
}

bool custom_bg_name_valid(const char *name) {
    if (!name || !*name || strnlen(name, THEME_BG_NAME_MAX) >= THEME_BG_NAME_MAX) return false;
    const unsigned char *p = (const unsigned char *)name;
    while (*p) {
        unsigned c = *p++;
        if (c < 32 || c == 127) return false;
        if (c < 128) continue;
        if (c < 0xc2 || c > 0xf4 || (c == 0xe0 && *p < 0xa0) ||
            (c == 0xed && *p >= 0xa0) || (c == 0xf0 && *p < 0x90) || (c == 0xf4 && *p >= 0x90)) return false;
        unsigned extra = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        while (extra--) if ((*p++ & 0xc0) != 0x80) return false;
    }
    return true;
}

static int locate(const custom_bg_album_t *a, const char *id) {
    if (!valid_id(id)) return -1;
    for (unsigned i = 0; i < a->count; ++i)
        if (!strcmp(a->entries[i].id, id)) return (int)i;
    return -1;
}

bool custom_bg_path(bool nav, const custom_bg_album_t *a, const char *id, char *out, size_t cap) {
    if (locate(a, id) < 0) return false;
    int n = snprintf(out, cap, "%s/%s.png", folder(nav), id);
    return n > 0 && (size_t)n < cap;
}

static uint32_t checksum(const custom_bg_album_t *a) {
    return crc32(0, (const Bytef *)a, offsetof(custom_bg_album_t, checksum));
}

static bool read_index(const char *path, bool nav, custom_bg_album_t *a, bool *missing) {
    FILE *fp = fopen(path, "rb");
    *missing = !fp && errno == ENOENT;
    if (!fp) return false;
    bool ok = fread(a, sizeof(*a), 1, fp) == 1 && fgetc(fp) == EOF && !ferror(fp);
    fclose(fp);
    if (!ok || a->magic != MAGIC + nav || a->count > THEME_BG_MAX_ITEMS || a->checksum != checksum(a)) return false;
    for (unsigned i = 0; i < a->count; ++i) {
        const custom_bg_entry_t *e = &a->entries[i];
        if (!valid_id(e->id) || !custom_bg_name_valid(e->name) ||
            locate(a, e->id) != (int)i) return false;
    }
    return true;
}

bool custom_bg_load(bool nav, custom_bg_album_t *a) {
    char path[160], backup[160];
    snprintf(path, sizeof(path), "%s/index.bin", folder(nav));
    snprintf(backup, sizeof(backup), "%s/index.bak", folder(nav));
    bool missing, no_backup;
    if (read_index(path, nav, a, &missing)) return true;
    if (read_index(backup, nav, a, &no_backup)) {
        if ((missing || !unlink(path)) && !rename(backup, path)) return true;
        memset(a, 0, sizeof(*a));
        return false;
    }
    memset(a, 0, sizeof(*a));
    a->magic = MAGIC + nav;
    return missing && no_backup;
}

static bool write_file(const char *path, const void *data, size_t size) {
    FILE *fp = fopen(path, "wb");
    if (!fp) return false;
    bool ok = fwrite(data, size, 1, fp) == 1 && !fflush(fp) && !fsync(fileno(fp));
    if (fclose(fp)) ok = false;
    if (!ok) unlink(path);
    return ok;
}

static bool commit(bool nav, custom_bg_album_t *a) {
    char path[160], tmp[160], bak[160];
    snprintf(path, sizeof(path), "%s/index.bin", folder(nav));
    snprintf(tmp, sizeof(tmp), "%s/index.tmp", folder(nav));
    snprintf(bak, sizeof(bak), "%s/index.bak", folder(nav));
    a->checksum = checksum(a);
    if (!write_file(tmp, a, sizeof(*a))) return false;
    if (unlink(bak) && errno != ENOENT) return false;
    bool saved = !rename(path, bak);
    if (!saved && errno != ENOENT) return false;
    if (rename(tmp, path)) {
        if (saved) rename(bak, path);
        return false;
    }
    if (saved) unlink(bak);
    return true;
}

// 仅在下次写入时清除断电遗留的无索引图片。/ Reclaim unindexed image remnants on the next write only.
static void reclaim(bool nav, const custom_bg_album_t *a) {
    DIR *dir = opendir(folder(nav));
    if (!dir) return;
    struct dirent *e;
    while ((e = readdir(dir))) {
        if (strlen(e->d_name) != 20 || strcmp(e->d_name + 16, ".png")) continue;
        char id[17], path[160];
        snprintf(id, sizeof(id), "%.16s", e->d_name);
        if (!valid_id(id) || locate(a, id) >= 0) continue;
        snprintf(path, sizeof(path), "%s/%s.png", folder(nav), id);
        unlink(path);
    }
    closedir(dir);
}

static bool ensure(const char *path) { return !mkdir(path, 0775) || errno == EEXIST; }

bool custom_bg_add(bool nav, custom_bg_album_t *a, const char *id, const char *name,
                   const uint8_t *png, size_t size) {
    if (!valid_id(id) || locate(a, id) >= 0 || a->count >= THEME_BG_MAX_ITEMS ||
        !custom_bg_name_valid(name) || !png || !size ||
        size > THEME_BG_PNG_MAX_BYTES || !ensure(CUSTOM_BG_ROOT) || !ensure(BASE) || !ensure(folder(nav))) return false;
    reclaim(nav, a);
    char path[160], tmp[160];
    snprintf(path, sizeof(path), "%s/%s.png", folder(nav), id);
    snprintf(tmp, sizeof(tmp), "%s/image.tmp", folder(nav));
    if (!write_file(tmp, png, size)) return false;
    if (rename(tmp, path)) { unlink(tmp); return false; }
    custom_bg_entry_t *e = &a->entries[a->count++];
    strcpy(e->id, id);
    strcpy(e->name, name);
    if (commit(nav, a)) return true;
    unlink(path);
    --a->count;
    return false;
}

bool custom_bg_remove(bool nav, custom_bg_album_t *a, const char *id) {
    char path[160];
    if (!custom_bg_path(nav, a, id, path, sizeof(path))) return false;
    int i = locate(a, id);
    memmove(a->entries + i, a->entries + i + 1, (a->count - i - 1) * sizeof(*a->entries));
    memset(&a->entries[--a->count], 0, sizeof(*a->entries));
    if (!commit(nav, a)) {
        (void)custom_bg_load(nav, a);
        return false;
    }
    unlink(path);
    return true;
}

// 仅接收裁剪器生成的灰度 PNG，逐块核对 CRC 和结束位置。/ Check chunk CRCs and exact end of cropper grayscale PNGs.
static uint32_t get32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

bool custom_bg_png_valid(bool nav, const uint8_t *p, size_t len) {
    if (len < THEME_BG_PNG_MIN_BYTES || len > THEME_BG_PNG_MAX_BYTES ||
        !theme_bg_png_valid_for_height(nav ? THEME_BG_NAV_HEIGHT : THEME_BG_HEIGHT, p, len) ||
        p[24] != 8 || p[28] != 0) return false;
    size_t pos = 8;
    bool data = false;
    while (len - pos >= 12) {
        const uint8_t *type = p + pos + 4;
        uint32_t size = get32(p + pos);
        if (size > len - pos - 12 || crc32(0, type, size + 4) != get32(type + 4 + size)) return false;
        if (pos > 8) {
            if (!memcmp(type, "IEND", 4)) return data && !size && pos + 12 == len;
            if (memcmp(type, "IDAT", 4)) return false;
            data |= size > 0;
        }
        pos += 12 + size;
    }
    return false;
}
