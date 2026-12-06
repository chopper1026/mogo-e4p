/*
 * 中文：运行态 CPU 频率仲裁纯策略实现。
 * English: Pure runtime CPU frequency arbitration policy implementation.
 */

#include "cpu_power_policy.h"

#include <limits.h>
#include <string.h>

static void extend_active_until(cpu_power_policy_t *policy, int64_t now_us, uint32_t hold_ms) {
    if (!policy || !hold_ms) return;
    const int64_t deadline = now_us + (int64_t)hold_ms * 1000LL;
    if (deadline > policy->active_until_us) policy->active_until_us = deadline;
}

void cpu_power_policy_init(cpu_power_policy_t *policy) {
    if (!policy) return;
    memset(policy, 0, sizeof(*policy));
}

bool cpu_power_policy_work_acquire(cpu_power_policy_t *policy, app_cpu_work_t work) {
    if (!policy || (unsigned)work >= APP_CPU_WORK_COUNT) return false;
    if (policy->work_refs[work] == UINT32_MAX || policy->total_work_refs == UINT32_MAX) return false;
    ++policy->work_refs[work];
    ++policy->total_work_refs;
    return true;
}

bool cpu_power_policy_work_release(cpu_power_policy_t *policy, app_cpu_work_t work,
                                   int64_t now_us, uint32_t tail_hold_ms) {
    if (!policy || (unsigned)work >= APP_CPU_WORK_COUNT) return false;
    if (policy->work_refs[work] == 0 || policy->total_work_refs == 0) return false;
    --policy->work_refs[work];
    --policy->total_work_refs;
    if (policy->total_work_refs == 0 && tail_hold_ms > 0) {
        extend_active_until(policy, now_us, tail_hold_ms);
    }
    return true;
}

void cpu_power_policy_note_activity(cpu_power_policy_t *policy, int64_t now_us, uint32_t hold_ms) {
    if (!policy) return;
    extend_active_until(policy, now_us, hold_ms ? hold_ms : APP_CPU_ACTIVE_HOLD_MS);
}

void cpu_power_policy_set_input_held(cpu_power_policy_t *policy, bool held,
                                     int64_t now_us, uint32_t hold_ms) {
    if (!policy) return;
    if (policy->input_held == held) return;
    policy->input_held = held;
    extend_active_until(policy, now_us, hold_ms ? hold_ms : APP_CPU_ACTIVE_HOLD_MS);
}

void cpu_power_policy_clear_activity(cpu_power_policy_t *policy) {
    if (!policy) return;
    policy->input_held = false;
    policy->active_until_us = 0;
}

bool cpu_power_policy_want_high(const cpu_power_policy_t *policy, int64_t now_us) {
    if (!policy) return true;
    return policy->total_work_refs > 0 || policy->input_held || now_us < policy->active_until_us;
}

int64_t cpu_power_policy_next_deadline_us(const cpu_power_policy_t *policy, int64_t now_us) {
    if (!policy) return 0;
    if (policy->total_work_refs > 0 || policy->input_held) return 0;
    if (now_us >= policy->active_until_us) return 0;
    return policy->active_until_us - now_us;
}
