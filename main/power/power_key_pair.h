#pragma once

#include "device_power.h"

#define POWER_KEY_DOUBLE_US 340000LL

/// 使用抬手采样时间，不用主循环消费时间；两次按键可能在同一轮取出。
/// Use sampled releases, not loop time; both clicks can arrive in the same poll.
static inline bool power_key_pair_feed(int64_t *first_us, device_power_key_releases_t releases,
                                       int64_t ignore_until_us) {
    const int64_t samples[] = {releases.older_us, releases.latest_us};
    for (unsigned i = 0; i < sizeof(samples) / sizeof(samples[0]); ++i) {
        const int64_t release_us = samples[i];
        if (!release_us || release_us < ignore_until_us) continue;
        if (*first_us >= ignore_until_us && *first_us > 0 && release_us > *first_us &&
            release_us - *first_us <= POWER_KEY_DOUBLE_US) {
            *first_us = 0;
            return true;
        }
        *first_us = release_us;
    }
    return false;
}
