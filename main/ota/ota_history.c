/*
 * SPDX-FileCopyrightText: 2026 mogo
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * 中文：最近一次 OTA 升级记录的 TF 卡两阶段原子持久化实现。
 * English: Implementation of two-stage atomic TF-card persistence for the latest OTA upgrade record.
 */
#include "ota_history.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef ESP_PLATFORM
#include "board_sd.h"
#endif

#ifndef OTA_HISTORY_DIR
#define OTA_HISTORY_DIR "/sdcard/.readpico"
#endif
#define OTA_HISTORY_PATH        OTA_HISTORY_DIR "/ota-history.bin"
#define OTA_HISTORY_TMP_PATH    OTA_HISTORY_DIR "/ota-history.tmp"
#define OTA_HISTORY_STAGED_PATH OTA_HISTORY_DIR "/ota-history-next.bin"
#define OTA_HISTORY_STAGED_TMP  OTA_HISTORY_DIR "/ota-history-next.tmp"

#define OTA_HISTORY_MAGIC        UINT32_C(0x4D4F4831) /* "MOH1" */
#define OTA_HISTORY_STAGED_MAGIC UINT32_C(0x4D4F4853) /* "MOHS" */
#define OTA_HISTORY_FORMAT_VER   UINT32_C(1)

typedef struct __attribute__((packed)) {
    uint8_t signed_verified;
    uint8_t reserved[3];
    char version[33];
    char date[16];
    char notes[384];
} ota_history_payload_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint32_t format_ver;
    uint32_t payload_bytes;
    uint32_t payload_crc;
    ota_history_payload_t payload;
} ota_history_file_t;

static bool sd_available(void) {
#ifdef ESP_PLATFORM
    return board_sd_is_mounted();
#else
    return true;
#endif
}

static uint32_t crc32_calc(const void *data, size_t len) {
    const unsigned char *p = (const unsigned char *)data;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= p[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc >> 1) ^ (0xEDB88320u & -(crc & 1u));
        }
    }
    return ~crc;
}

static void copy_utf8_safe(char *dst, size_t cap, const char *src) {
    if (!dst || !cap) return;
    dst[0] = 0;
    if (!src || !src[0]) return;
    size_t len = strnlen(src, cap - 1);
    while (len > 0 && ((unsigned char)src[len] & 0xC0) == 0x80) --len;
    if (len > 0) {
        size_t pos = len;
        while (pos > 0 && ((unsigned char)src[pos - 1] & 0xC0) == 0x80) --pos;
        if (pos > 0) {
            unsigned char lead = (unsigned char)src[pos - 1];
            size_t need = lead < 0x80 ? 1 : (lead & 0xE0) == 0xC0 ? 2 :
                          (lead & 0xF0) == 0xE0 ? 3 : (lead & 0xF8) == 0xF0 ? 4 : 1;
            if (len - (pos - 1) < need) len = pos - 1;
        }
    }
    memcpy(dst, src, len);
    dst[len] = 0;
}

static bool ensure_dir(void) {
    struct stat st;
    if (stat(OTA_HISTORY_DIR, &st) == 0) return S_ISDIR(st.st_mode);
    return mkdir(OTA_HISTORY_DIR, 0755) == 0 || errno == EEXIST;
}

static bool payload_valid(const ota_history_payload_t *p) {
    return p &&
           p->version[0] != '\0' &&
           p->version[sizeof(p->version) - 1] == '\0' &&
           p->date[sizeof(p->date) - 1] == '\0' &&
           p->notes[sizeof(p->notes) - 1] == '\0';
}

static bool write_record(const char *path, const char *tmp_path, uint32_t magic,
                         const ota_history_payload_t *payload) {
    if (!sd_available() || !payload_valid(payload) || !ensure_dir()) return false;
    ota_history_file_t file;
    memset(&file, 0, sizeof(file));
    file.magic = magic;
    file.format_ver = OTA_HISTORY_FORMAT_VER;
    file.payload_bytes = (uint32_t)sizeof(file.payload);
    file.payload = *payload;
    file.payload_crc = crc32_calc(&file.payload, sizeof(file.payload));

    FILE *fp = fopen(tmp_path, "wb");
    if (!fp) return false;
    bool ok = fwrite(&file, 1, sizeof(file), fp) == sizeof(file) && fflush(fp) == 0;
    if (ok) {
        int fd = fileno(fp);
        if (fd >= 0) (void)fsync(fd);
    }
    if (fclose(fp) != 0) ok = false;
    if (!ok) {
        (void)unlink(tmp_path);
        return false;
    }
    // FatFs 上 rename 到已存在目标可能失败，先删旧文件再改名。
    // FatFs rename can fail when the destination exists; unlink first before renaming.
    (void)unlink(path);
    if (rename(tmp_path, path) != 0) {
        (void)unlink(tmp_path);
        return false;
    }
    return true;
}

static bool read_record(const char *path, uint32_t expected_magic, ota_history_payload_t *out, bool *existed) {
    if (existed) *existed = false;
    if (!sd_available() || !out) return false;
    memset(out, 0, sizeof(*out));
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    if (existed) *existed = true;
    ota_history_file_t file;
    size_t got = fread(&file, 1, sizeof(file), fp);
    int extra = fgetc(fp);
    (void)fclose(fp);
    if (got != sizeof(file) || extra != EOF) return false;
    if (file.magic != expected_magic || file.format_ver != OTA_HISTORY_FORMAT_VER ||
        file.payload_bytes != (uint32_t)sizeof(file.payload)) {
        return false;
    }
    if (crc32_calc(&file.payload, sizeof(file.payload)) != file.payload_crc) return false;
    if (!payload_valid(&file.payload)) return false;
    *out = file.payload;
    return true;
}

static void payload_to_history(ota_history_t *dst, const ota_history_payload_t *src) {
    memset(dst, 0, sizeof(*dst));
    if (!payload_valid(src)) return;
    dst->valid = true;
    dst->signed_verified = src->signed_verified != 0;
    copy_utf8_safe(dst->version, sizeof(dst->version), src->version);
    copy_utf8_safe(dst->date, sizeof(dst->date), src->date);
    copy_utf8_safe(dst->notes, sizeof(dst->notes), src->notes);
}

bool ota_history_format_build_date(const char *app_date, char *out, size_t cap) {
    if (!out || !cap) return false;
    out[0] = 0;
    if (!app_date || !app_date[0]) return false;
    // 已是 YYYY-MM-DD 格式时直接复核并拷贝。/ Accept YYYY-MM-DD directly.
    int y = 0, m = 0, d = 0;
    if (sscanf(app_date, "%4d-%2d-%2d", &y, &m, &d) == 3 &&
        y >= 2024 && y <= 2099 && m >= 1 && m <= 12 && d >= 1 && d <= 31) {
        snprintf(out, cap, "%04d-%02d-%02d", y, m, d);
        return true;
    }
    char mon[4] = {0};
    if (sscanf(app_date, "%3s %d %d", mon, &d, &y) != 3) return false;
    static const char *const kMonths[12] = {
        "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
    };
    m = 0;
    for (int i = 0; i < 12; ++i) {
        if (!strcmp(mon, kMonths[i])) {
            m = i + 1;
            break;
        }
    }
    if (!m || y < 2024 || y > 2099 || d < 1 || d > 31) return false;
    snprintf(out, cap, "%04d-%02d-%02d", y, m, d);
    return true;
}

bool ota_history_stage(const pico_release_t *release, const char *date_ymd, bool signed_verified) {
    if (!release || !release->version[0] || !sd_available()) return false;
    ota_history_payload_t payload;
    memset(&payload, 0, sizeof(payload));
    payload.signed_verified = signed_verified ? 1 : 0;
    copy_utf8_safe(payload.version, sizeof(payload.version), release->version);
    if (date_ymd && date_ymd[0]) {
        copy_utf8_safe(payload.date, sizeof(payload.date), date_ymd);
    }
    copy_utf8_safe(payload.notes, sizeof(payload.notes), release->notes);
    return write_record(OTA_HISTORY_STAGED_PATH, OTA_HISTORY_STAGED_TMP, OTA_HISTORY_STAGED_MAGIC, &payload);
}

void ota_history_clear_staged(void) {
    if (!sd_available()) return;
    (void)unlink(OTA_HISTORY_STAGED_PATH);
    (void)unlink(OTA_HISTORY_STAGED_TMP);
}

bool ota_history_load(const char *running_version, const char *build_date_ymd, ota_history_t *out) {
    if (out) memset(out, 0, sizeof(*out));
    if (!sd_available()) return false;

    ota_history_payload_t staged;
    bool staged_existed = false;
    if (read_record(OTA_HISTORY_STAGED_PATH, OTA_HISTORY_STAGED_MAGIC, &staged, &staged_existed)) {
        if (running_version && running_version[0] && !strcmp(staged.version, running_version)) {
            if (!staged.date[0] && build_date_ymd && build_date_ymd[0]) {
                copy_utf8_safe(staged.date, sizeof(staged.date), build_date_ymd);
            }
            if (write_record(OTA_HISTORY_PATH, OTA_HISTORY_TMP_PATH, OTA_HISTORY_MAGIC, &staged)) {
                (void)unlink(OTA_HISTORY_STAGED_PATH);
                if (out) payload_to_history(out, &staged);
                return true;
            }
        } else {
            // 未进入目标版本（回滚或取消）：清理暂存，保留既有历史。
            // Target version did not boot (rollback or abort): drop staged entry without overwriting prior history.
            (void)unlink(OTA_HISTORY_STAGED_PATH);
        }
    } else if (staged_existed) {
        (void)unlink(OTA_HISTORY_STAGED_PATH);
    }

    ota_history_payload_t saved;
    if (!read_record(OTA_HISTORY_PATH, OTA_HISTORY_MAGIC, &saved, NULL)) return false;
    if (out) payload_to_history(out, &saved);
    return true;
}
