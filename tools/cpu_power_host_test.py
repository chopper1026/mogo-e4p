#!/usr/bin/env python3
"""中文：验证运行态 CPU 320/53 MHz 频控纯策略状态机及 IDF 睡眠保留契约。
English: Verify runtime CPU 320/53 MHz frequency arbitration policy and IDF sleep-retention contracts.
"""
from pathlib import Path
import subprocess
import tempfile

from run_reader_baseline import toolchain

ROOT = Path(__file__).resolve().parents[1]
POLICY_C = ROOT / "main/power/cpu_power_policy.c"
WRAPPER_C = ROOT / "main/power/cpu_power.c"
SDKCONFIG_DEFAULTS = ROOT / "sdkconfig.defaults"

TEST_C = r'''
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include "cpu_power_policy.h"

int main(void) {
    cpu_power_policy_t p;
    cpu_power_policy_init(&p);

    // 初始状态允许降频，无需定时器。/ Initial state allows idle drop without a timer.
    assert(!cpu_power_policy_want_high(&p, 0));
    assert(cpu_power_policy_next_deadline_us(&p, 0) == 0);

    // 越界与下溢保护。/ Out-of-range and underflow guards.
    assert(!cpu_power_policy_work_acquire(&p, APP_CPU_WORK_COUNT));
    assert(!cpu_power_policy_work_release(&p, APP_CPU_WORK_DISPLAY, 1000, 500));
    assert(!cpu_power_policy_work_release(&p, APP_CPU_WORK_COUNT, 1000, 500));
    assert(p.total_work_refs == 0);

    // 嵌套工作域持锁与尾窗：仅在最后一份工作释放时开启尾窗。
    // Nested work holds and tail window: tail starts only when total_work_refs hits zero.
    assert(cpu_power_policy_work_acquire(&p, APP_CPU_WORK_BOOT));
    assert(cpu_power_policy_work_acquire(&p, APP_CPU_WORK_DISPLAY));
    assert(cpu_power_policy_work_acquire(&p, APP_CPU_WORK_DISPLAY));
    assert(p.total_work_refs == 3);
    assert(cpu_power_policy_want_high(&p, 100000));
    assert(cpu_power_policy_next_deadline_us(&p, 100000) == 0);

    assert(cpu_power_policy_work_release(&p, APP_CPU_WORK_DISPLAY, 200000, 1500));
    assert(p.total_work_refs == 2);
    assert(p.active_until_us == 0);
    assert(cpu_power_policy_work_release(&p, APP_CPU_WORK_BOOT, 250000, 1500));
    assert(p.total_work_refs == 1);
    assert(p.active_until_us == 0);

    // 最后一个持锁释放，保留 500 ms 尾窗。/ Final release arms a 500 ms tail window.
    assert(cpu_power_policy_work_release(&p, APP_CPU_WORK_DISPLAY, 1000000, 500));
    assert(p.total_work_refs == 0);
    assert(cpu_power_policy_want_high(&p, 1000000));
    assert(cpu_power_policy_next_deadline_us(&p, 1000000) == 500000);
    assert(cpu_power_policy_want_high(&p, 1499999));
    assert(cpu_power_policy_next_deadline_us(&p, 1499999) == 1);
    assert(!cpu_power_policy_want_high(&p, 1500000));
    assert(cpu_power_policy_next_deadline_us(&p, 1500000) == 0);

    // note_activity 单调扩展且 0 默认使用 APP_CPU_ACTIVE_HOLD_MS。
    // note_activity extends monotonically and 0 defaults to APP_CPU_ACTIVE_HOLD_MS.
    cpu_power_policy_note_activity(&p, 2000000, 0);
    assert(cpu_power_policy_next_deadline_us(&p, 2000000) == (int64_t)APP_CPU_ACTIVE_HOLD_MS * 1000LL);
    cpu_power_policy_note_activity(&p, 2100000, 100); // shorter window must not shrink deadline
    assert(cpu_power_policy_next_deadline_us(&p, 2100000) == (int64_t)APP_CPU_ACTIVE_HOLD_MS * 1000LL - 100000);
    cpu_power_policy_note_activity(&p, 3000000, 2000);
    assert(cpu_power_policy_next_deadline_us(&p, 3000000) == 2000000);

    // 触摸/按键按住期间永久保持高频且不挂定时器，抬手后开启保持窗口。
    // Held input keeps high frequency without a timer; release starts the hold tail.
    cpu_power_policy_set_input_held(&p, true, 6000000, 1500);
    assert(cpu_power_policy_want_high(&p, 99999999));
    assert(cpu_power_policy_next_deadline_us(&p, 99999999) == 0);
    // 重复置 true 不应出错。/ Duplicate true is a no-op.
    cpu_power_policy_set_input_held(&p, true, 7000000, 1500);
    assert(cpu_power_policy_want_high(&p, 99999999));

    cpu_power_policy_set_input_held(&p, false, 10000000, 1500);
    assert(cpu_power_policy_want_high(&p, 10000000));
    assert(cpu_power_policy_next_deadline_us(&p, 10000000) == 1500000);
    assert(!cpu_power_policy_want_high(&p, 11500000));

    // 睡眠前清空活跃尾窗与按住态，允许立即降频，但不篡改仍持有的工作引用。
    // clear_activity drops tail/held state before sleep without corrupting active work refs.
    cpu_power_policy_set_input_held(&p, true, 12000000, 1500);
    cpu_power_policy_clear_activity(&p);
    assert(!cpu_power_policy_want_high(&p, 12000000));
    assert(cpu_power_policy_next_deadline_us(&p, 12000000) == 0);

    assert(cpu_power_policy_work_acquire(&p, APP_CPU_WORK_PREFETCH));
    cpu_power_policy_clear_activity(&p);
    assert(cpu_power_policy_want_high(&p, 12000000));
    assert(cpu_power_policy_work_release(&p, APP_CPU_WORK_PREFETCH, 12000000, 0));
    assert(!cpu_power_policy_want_high(&p, 12000000));

    // 溢出保护。/ Overflow guard.
    p.work_refs[APP_CPU_WORK_USB] = UINT32_MAX;
    p.total_work_refs = UINT32_MAX;
    assert(!cpu_power_policy_work_acquire(&p, APP_CPU_WORK_USB));

    puts("PASS: cpu_power_policy state machine");
    return 0;
}
'''


def test_policy(work: Path) -> None:
    env, compiler = toolchain(work)
    src = work / "cpu_power_test.c"
    exe = work / "cpu_power_test"
    src.write_text(TEST_C)
    cmd = compiler + [
        "-std=c11",
        "-Wall",
        "-Wextra",
        "-Werror",
        "-fsanitize=address,undefined",
        "-g",
        f"-I{ROOT / 'main/power'}",
        str(POLICY_C),
        str(src),
        "-o",
        str(exe),
    ]
    subprocess.run(cmd, env=env, check=True)
    subprocess.run([str(exe)], env=env, check=True)


def test_contracts() -> None:
    defaults = SDKCONFIG_DEFAULTS.read_text()
    for line in (
        "CONFIG_PM_ENABLE=y",
        "CONFIG_FREERTOS_USE_TICKLESS_IDLE=n",
    ):
        assert line in defaults, f"missing {line} in sdkconfig.defaults"

    wrapper = WRAPPER_C.read_text()
    code_lines = [line for line in wrapper.splitlines() if not line.lstrip().startswith("//")]
    code = "\n".join(code_lines)
    assert "sleep_cpu_configure(true)" in code, "missing sleep_cpu_configure(true) restoration helper"
    assert ".max_freq_mhz = mhz" in code and ".min_freq_mhz = mhz" in code, \
        "apply_cpu_freq_mhz must cap both max and min freq to block rtos0/rtos1 SysTick bounce"
    assert "s_sleep_retention_armed = false;" in code, \
        "apply_cpu_freq_mhz must mark CPU retention disarmed on frequency switches"
    sleep_body = code[code.index("void app_cpu_power_prepare_sleep"):]
    sync_idx = sleep_body.index("sync_locked(")
    ret_idx = sleep_body.rindex("ensure_sleep_retention_locked();")
    assert sync_idx < ret_idx, "ensure_sleep_retention_locked must run after frequency drop before sleep"

    # F1 & F3: 每次入睡循环前须再次准备 CPU 保持区，自动锁屏清白与 GC16 须持有显示高频锁。
    # F1 & F3: re-prepare CPU retention before every sleep entry and hold DISPLAY high-freq around lock clear/GC16.
    sleep_c = (ROOT / "main/power/sleep.c").read_text()
    loop_body = sleep_c[sleep_c.index("for (;;) {"):sleep_c.index("app_s31_light_sleep_start()")]
    assert "app_cpu_power_prepare_sleep();" in loop_body, \
        "light_sleep_wait_until loop must re-arm CPU retention before each app_s31_light_sleep_start"
    lock_clear_body = sleep_c[sleep_c.index("epd_hl_update_screen_from_white") - 300:
                              sleep_c.index("epd_hl_update_screen_from_white") + 200]
    assert "app_cpu_power_work_acquire(APP_CPU_WORK_DISPLAY)" in lock_clear_body and \
           "app_cpu_power_work_release(APP_CPU_WORK_DISPLAY" in lock_clear_body, \
        "auto-lock clear + from-white GC16 must hold APP_CPU_WORK_DISPLAY"

    # F4: Wi-Fi 省电切换由互斥锁串行化并受业务租约抑制计数保护。
    # F4: Wi-Fi PS transitions must serialize via mutex and obey s_ps_inhibit_refs.
    wifi_c = (ROOT / "components/wifi_transfer/wifi_transfer.c").read_text()
    assert "s_ps_inhibit_refs == 0" in wifi_c and "xSemaphoreTake(mu, portMAX_DELAY)" in wifi_c, \
        "wifi_transfer PS switching must serialize via mutex and guard with s_ps_inhibit_refs"

    # F7: 头文件不硬编码过期的 1500 ms 尾窗描述。/ F7: header docs must not hardcode stale 1500 ms.
    hdr = (ROOT / "main/power/cpu_power.h").read_text()
    assert "1500 ms" not in hdr and "APP_CPU_ACTIVE_HOLD_MS" in hdr

    print("PASS: cpu_power sdkconfig, sleep-retention, lock-clear and Wi-Fi PS contracts")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="cpu-power-") as folder:
        test_policy(Path(folder))
        test_contracts()
