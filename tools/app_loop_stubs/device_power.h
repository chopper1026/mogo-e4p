/* 中文：调度测试替身。/ English: Scheduler test shim. */
#pragma once
#include "common.h"
esp_err_t device_power_refresh(void);
typedef void (*device_power_key_wake_cb_t)(void);
static inline void device_power_key_sampler_set_wake_cb(device_power_key_wake_cb_t cb) { (void)cb; }
