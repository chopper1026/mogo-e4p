// 主任务独占，浅睡只采集到内存，文件操作不进入绘制或电源驱动。
// Main-task owned. Sleep collects into RAM only. Files stay outside painting and the power driver.
#include "power_history.h"
#include "book_store.h"
#include "device_power.h"
#include "device_zone.h"
#include "epdiy.h"
#include "esp_crc.h"
#include "esp_timer.h"
#include "memory_manager.h"
#include "time_sync_policy.h"
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { WEEK = 7*86400, CAPACITY = WEEK/300 + 512, MAGIC = 0x3148504d };
typedef struct {
    uint32_t magic, sequence, count;
    power_point_t points[CAPACITY];
} history_t;

static history_t *history;
static const char *const paths[] = {"/flash/.mogo-power-0.bin", "/flash/.mogo-power-1.bin"};
static int active = -1;
static bool loaded, dirty, discontinuity = true;
static int64_t next_poll, next_flush, last_valid_us;
static uint32_t last_utc;
static power_point_t live;

static size_t payload_size(const history_t *data) {
    return offsetof(history_t, points) + data->count * sizeof(power_point_t);
}

// I/O 错误不能当成空记录覆盖。/ Never treat an I/O error as an empty history.
static int read_slot(int slot, history_t *data) {
    FILE *file = fopen(paths[slot], "rb");
    if (!file) return errno == ENOENT ? 0 : -1;
    uint32_t crc;
    bool ok = fread(data, offsetof(history_t, points), 1, file) == 1 &&
        data->magic == MAGIC && data->count && data->count <= CAPACITY &&
        fread(data->points, sizeof(power_point_t), data->count, file) == data->count &&
        fread(&crc, sizeof(crc), 1, file) == 1 && fgetc(file) == EOF &&
        crc == esp_crc32_le(0, (const uint8_t *)data, payload_size(data));
    bool error = ferror(file);
    if (fclose(file) || error) return -1;
    for (unsigned i = 0; ok && i < data->count; ++i) {
        const power_point_t *p = &data->points[i];
        ok = p->level <= 100 && p->gap <= 1 && p->charging <= 1 && !p->reserved &&
             app_time_sync_clock_valid(p->utc) && (!i || data->points[i-1].utc < p->utc);
    }
    return ok ? 1 : 0;
}

static void drop_front(history_t *data, unsigned count) {
    data->count -= count;
    memmove(data->points, data->points+count, data->count*sizeof(power_point_t));
}

static bool load_slots(void) {
    if (book_store_prepare_data() != ESP_OK) return false;
    history_t *tmp = mm_alloc(MM_OWNER_FILE_JOB, MM_POOL_PSRAM, sizeof(*tmp), 0, 0);
    if (!tmp) return false;
    int best = -1;
    uint32_t sequence = 0;
    bool ok = true;
    for (int i = 0; i < 2; ++i) {
        int status = read_slot(i, tmp);
        if (status < 0) { ok = false; break; }
        if (status && (best < 0 || (int32_t)(tmp->sequence - sequence) > 0)) {
            best = i;
            sequence = tmp->sequence;
        }
    }
    if (ok && best >= 0) {
        ok = read_slot(best, tmp) == 1;
        if (ok) {
            // 卷稍后才可用时，保留本次开机的观测。/ Merge current-session samples after a late mount.
            while (tmp->count && history->count && tmp->points[tmp->count-1].utc >= history->points[0].utc)
                --tmp->count;
            if (tmp->count + history->count > CAPACITY)
                drop_front(tmp, tmp->count + history->count - CAPACITY);
            memcpy(tmp->points+tmp->count, history->points, history->count*sizeof(power_point_t));
            tmp->count += history->count;
            memcpy(history, tmp, payload_size(tmp));
            active = best;
        }
    }
    mm_free(tmp);
    return ok;
}

static void save_history(void) {
    if (!history || !dirty) return;
    if (!loaded) loaded = load_slots();
    if (!loaded || !book_store_flash_ready() || !epd_flash_begin()) return;
    int slot = active == 0 ? 1 : 0;
    FILE *file = fopen(paths[slot], "wb");
    if (file) {
        history->magic = MAGIC;
        ++history->sequence;
        size_t size = payload_size(history);
        uint32_t crc = esp_crc32_le(0, (const uint8_t *)history, size);
        bool ok = fwrite(history, size, 1, file) == 1 && fwrite(&crc, sizeof(crc), 1, file) == 1 &&
                  fflush(file) == 0 && fsync(fileno(file)) == 0;
        if (fclose(file) == 0 && ok) {
            active = slot;
            dirty = false;
        }
    }
    epd_flash_end();
}

static void observe(uint32_t utc, int64_t us, int level, bool charging) {
    power_point_t previous = live;
    live = (power_point_t){0};
    if (!app_time_sync_clock_valid(utc) || level < 0 || level > 100) {
        discontinuity = true;
        return;
    }
    // 校时跳变、重启和长时间缺测均断开。/ Break on clock jumps, restarts and long gaps.
    int64_t elapsed = (us-last_valid_us)/1000000;
    int64_t skew = (int64_t)utc-last_utc-elapsed;
    if (elapsed > 600 || skew < -5 || skew > 5 || utc < last_utc) discontinuity = true;
    last_valid_us = us;
    last_utc = utc;
    while (history->count && history->points[history->count-1].utc > utc) --history->count;
    unsigned expired = 0;
    while (expired < history->count && history->points[expired].utc < utc-WEEK) ++expired;
    if (expired) { drop_front(history, expired); dirty = true; }
    power_point_t *last = history->count ? &history->points[history->count-1] : NULL;
    // 充放电切换前补上上一状态的末点，短周期内的变化也能分别计入。
    // Keep the last level of the outgoing phase so short charge/discharge cycles stay separate.
    if (last && previous.utc > last->utc && previous.utc < utc && (discontinuity || previous.charging != charging) &&
        previous.level != last->level) {
        if (history->count == CAPACITY) drop_front(history, 1);
        last = &history->points[history->count++];
        *last = previous;
    }
    live = (power_point_t){utc, level, charging, discontinuity || !last || utc-last->utc > 600, 0};
    if (last && last->utc == utc) {
        live.gap |= last->gap;
        *last = live;
    } else {
        if (last && !live.gap && last->charging == charging && utc-last->utc < 300) return;
        if (history->count == CAPACITY) drop_front(history, 1);
        history->points[history->count++] = live;
    }
    dirty = true;
    discontinuity = false;
}

static void poll_history(bool asleep, bool reading) {
    int64_t us = esp_timer_get_time();
    if (us < next_poll) return;
    next_poll = us + 1000000;
    if (!history) {
        if (asleep) return;
        history = mm_alloc(MM_OWNER_SYSTEM, MM_POOL_PSRAM, sizeof(*history), 0, 0);
        if (!history) { next_poll = us + 60000000; return; }
        memset(history, 0, sizeof(*history));
        loaded = load_slots();
        next_flush = us + 3600000000LL;
    }
    const pmu_snapshot_t *p = device_power_get();
    observe(time(NULL), us, pmu_battery_percent(p), pmu_battery_charging(p));
    if (!asleep && !reading && us >= next_flush) power_history_flush();
}

void power_history_poll(bool asleep) {
    poll_history(asleep, false);
}

void power_history_poll_reader(void) {
    poll_history(false, true);
}

void power_history_flush(void) {
    // 保留最后一次电量变化，避免在关机前丢掉不足五分钟的尾段。
    // Keep a final changed reading even if shutdown precedes the next five-minute sample.
    if (history && history->count) {
        const power_point_t *last = &history->points[history->count-1];
        if (live.utc > last->utc && live.level != last->level) {
            if (history->count == CAPACITY) drop_front(history, 1);
            history->points[history->count++] = live;
            dirty = true;
        }
    }
    save_history();
    next_flush = esp_timer_get_time() + 3600000000LL;
}

static void accumulate(power_period_t *bin, const power_point_t *a, const power_point_t *b) {
    int change = b->level - a->level;
    if (b->gap) {
        bin->gap = true;
        bin->gap_delta += change;
    } else {
        bin->measured = true;
        if (change < 0) bin->used += -change;
        else bin->gained += change;
    }
    if (bin->first < 0) bin->first = a->level;
    bin->last = b->level;
}

void power_history_view(power_view_t *view, bool week) {
    *view = (power_view_t){.count=week ? 7 : 24, .level=-1};
    uint32_t now = time(NULL);
    if (live.utc && live.utc <= now && now-live.utc <= 600) view->level = live.level;
    if (!app_time_sync_clock_valid(now)) {
        view->level = pmu_battery_percent(device_power_get());
        return;
    }
    int64_t midnight = device_local_seconds(now)/86400*86400;
    uint32_t end = now;
    for (int i = view->count-1; i >= 0; --i) {
        int64_t start = end - 3600;
        if (week) {
            int64_t civil = midnight - (6-i)*86400;
            if (!device_zone_to_utc(device_zone_current(), civil, &start))
                start = civil - device_zone_minutes(device_zone_current(), end)*60;
        }
        view->period[i] = (power_period_t){.start=start, .end=end, .first=-1, .last=-1};
        end = start;
    }
    if (!history) return;
    view->points = history->points;
    view->length = history->count;
    view->live = live;
    // 变化归到后一个采样所在时段，跨断点的差值单列。/ Assign changes to the later observation, keeping gaps separate.
    int index = 0;
    const power_point_t *prev = NULL;
    for (int i = 0; i <= view->length; ++i) {
        const power_point_t *p = i == view->length ? &view->live : &view->points[i];
        if (p->utc > now || (prev && p->utc <= prev->utc)) break;
        if (p->utc < view->period[0].start) { prev = p; continue; }
        while (index+1 < view->count && p->utc > view->period[index].end) ++index;
        power_period_t *bin = &view->period[index];
        if (prev && (prev->utc >= view->period[0].start || p->gap)) accumulate(bin, prev, p);
        else bin->first = bin->last = p->level;
        prev = p;
    }
    for (int i = 0; i < view->count; ++i) {
        view->used += view->period[i].used;
        view->measured |= view->period[i].measured;
        view->has_gap |= view->period[i].gap;
    }
}
