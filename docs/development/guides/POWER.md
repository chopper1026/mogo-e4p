# S31 耗电优化 / S31 power tuning

本页记录本分支相对 mogo `v1.1.3` 增加的省电改动、边界与回退。改动移植自
[mmmtex/read-pico-reader](https://github.com/mmmtex/read-pico-reader) 的 S31 分支（commit `1a5ec78`，
其 `docs/POWER.md` 为原始说明）。

This page records the power savings this branch adds on top of mogo `v1.1.3`, their boundaries and
rollback. The changes are ported from the S31 branch of
[mmmtex/read-pico-reader](https://github.com/mmmtex/read-pico-reader) (commit `1a5ec78`; its
`docs/POWER.md` is the original write-up).

## 1. 运行时降频 / Runtime frequency scaling

- `CONFIG_PM_ENABLE=y`（`sdkconfig.defaults`），但 **不启用自动浅睡**。
- 活动时锁 320 MHz；页面静止且静默 ≥900 ms 后释放到 80 MHz，同时把主循环轮询从 5 ms 放宽到 20 ms。
- 每次真实输入（触摸、按键、BLE 翻页、待切页/弹窗）立即回到 5 ms 与最高主频。
- 显示出口 `display_present_begin()` 持推屏锁，面板扫描/推屏期间强制最高主频；嵌套只计数，最外层升频。
- 浅睡仍由 `main/power/sleep.c` 的显式事务负责（关 LCD、停 SD、断轨、降引脚）；IDF 自动浅睡会绕过
  那套准备，因此保持关闭。

- `CONFIG_PM_ENABLE=y` in `sdkconfig.defaults`, with automatic light sleep **off**.
- 320 MHz while active; after ≥900 ms of quiet on a static page the CPU drops to 80 MHz and the main
  loop poll widens from 5 ms to 20 ms.
- Real input (touch, keys, BLE page turns, pending page/dialog work) returns to 5 ms and max frequency
  immediately.
- `display_present_begin()` holds a render lock across every panel scan/present; nesting is counted and
  only the outermost acquisition raises the frequency.
- Light sleep remains owned by the explicit transaction in `main/power/sleep.c` (LCD off, SD parked,
  rails cut, pins held). IDF automatic light sleep stays off because it would bypass that preparation.

## 2. BLE 重连退避 / BLE reconnect back-off

自动重连从固定 4 s 改为 4/8/16/32/60 s 指数退避（封顶 60 s）；链路真正建立、用户主动重连或
`ble_pt_reset_failure()` 清零。翻页器关掉或走出范围时，不再出现「4 s 重试 + 10 s 连接超时」的
持续扫描。

Auto-reconnect now backs off 4/8/16/32/60 s (capped at 60 s) instead of a fixed 4 s. A real link, an
explicit user reconnect or `ble_pt_reset_failure()` clears the count. A powered-off or out-of-range
remote no longer degenerates into continuous scanning from a 4 s retry plus a 10 s connect timeout.

## 3. 没有重复移植的部分 / What was deliberately not re-ported

- **锁屏待机统计与降频日志**：mogo 已有 `main/power/sleep.c` 的 `SLEEP_SUMMARY` 与
  `main/diagnostics/lock_sleep_trace.c`，不重复加一套计数。
- **离线对时失败退避**：mogo 的 `main/time/time_sync_policy.h` 已有 30 分钟失败冷却与每次开机最多
  3 次尝试，单纯的 5→60 分钟退避收益有限，且会改动已锁定的对时节奏与宿主测试，因此保持原样。
- **扩展口 I2C 连读**：上游实现本来就按单次事务读，且深睡回归按 I/O 调用序号注入故障，不改。

- **Standby accounting / frequency logs**: mogo already has `SLEEP_SUMMARY` in `main/power/sleep.c`
  and `main/diagnostics/lock_sleep_trace.c`; duplicating counters adds no value.
- **Offline clock retry back-off**: `main/time/time_sync_policy.h` already has a 30-minute failure
  cooldown and at most three attempts per boot. A 5→60 minute back-off adds little and would change a
  pinned cadence and its host tests, so it stays as shipped.
- **Combined expander read**: the upstream path already reads in one transaction, and the deep-sleep
  regression injects faults by I/O call ordinal; untouched.

## 4. 验证范围 / Verification scope

- 本分支已完成 `idf.py --preview` 的 S31 编译验证与产物核对（见 `PROVENANCE.md`）。
- 实机仍需验收：面板扫描是否出现欠载（日志 `line queue underrun`）、触摸/翻页延迟、BLE 回连时间、
  静止阅读与锁屏待机电流。
- 没有串口时，可观察 `power_policy` 启动行确认 PM 生效：
  `runtime PM 80..320 MHz, automatic light sleep off`。

- This branch has been compiled and its artifacts checked with `idf.py --preview` for S31 (see
  `PROVENANCE.md`).
- Hardware acceptance is still required: panel underrun (`line queue underrun`), touch/page-turn
  latency, BLE reconnect time, static-reading and lock-screen standby current.
- Without a serial console, the `power_policy` boot line confirms PM is active:
  `runtime PM 80..320 MHz, automatic light sleep off`.

## 5. 回退 / Rollback

- 整体回退：删除 `sdkconfig.defaults` 中的 `CONFIG_PM_ENABLE=y`（`power_policy` 会打印
  `PM disabled in sdkconfig` 并保持固定主频）。
- 只在运行时钉死主频：把 `main/power/power_policy.c` 的 `APP_POWER_IDLE_MHZ` 改成 320。
- BLE 退避回退：把 `BLE_PT_RECONNECT_MAX_MS` 改回 4000，并把 `s_reconnect_fail` 的位移逻辑去掉。

- Full rollback: remove `CONFIG_PM_ENABLE=y` from `sdkconfig.defaults` (`power_policy` then logs
  `PM disabled in sdkconfig` and keeps the fixed frequency).
- Pin the frequency at runtime only: set `APP_POWER_IDLE_MHZ` in `main/power/power_policy.c` to 320.
- BLE rollback: set `BLE_PT_RECONNECT_MAX_MS` back to 4000 and drop the `s_reconnect_fail` shift.
