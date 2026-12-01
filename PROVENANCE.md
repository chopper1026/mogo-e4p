# 来源与验证 / Provenance

本文件记录本仓库的代码来源、与设备的对应关系，以及后续改动的出处。

## 1. 固件来源 / Firmware source

| 项 | 值 |
| --- | --- |
| 设备固件 | `mogo-e4p`（mogo，1.1.3） |
| 源码上游 | <https://github.com/chopper1026/mogo-e4p>，tag `v1.1.3` |
| 源码归档 | `https://codeload.github.com/chopper1026/mogo-e4p/zip/refs/tags/v1.1.3`（7,180,737 B，SHA-256 `CAB5417A9DB69C0DEB7471DBCE802BCA1C62793703D7B87D73448A861137976B`） |
| 项目名 | `Read_Pico`（`CMakeLists.txt`） |
| 芯片 / 工具链 | ESP32-S31（preview）/ ESP-IDF v6.1 |
| 构建 | `idf.py --preview -DSDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.ci" set-target esp32s31` → `idf.py --preview build` |
| 版本号 | `1.1.3`（沿用上游发布号，便于设备端 OTA 判定；本地测试按上游约定不递增） |

上游 `chopper1026/mogo-e4p` 基于 `wegooo-cell/read-pico-reader`（kiikoread）与 MindReset 板级实现开发。

## 2. 二进制核对 / Binary cross-check

设备上的 `614bdf2a-b8eb-4bee-b8ea-13f5058c6689.bin`（4,627,408 B，SHA-256
`01E418355DB2801E31E266A5049B508AADA254B2685AC40F8289433412834FE1`）与 v1.1.3 源码逐项一致：

- 分区表（`partitions_16M.csv` 写入 0x8000）：`otadata 0xD000/0x2000`、`phy_init 0xF000/0x1000`、
  `ota_0 0x10000/0x500000`、`ota_1 0x510000/0x500000`、`storage 0xA10000/0x5E8000`、
  `nvs 0xFF8000/0x8000`；二进制 0x10000 处镜像头为 6 段、入口 `0x2F000B14`。
- 应用描述（0x10020）：`version=1.1.3`、`project=Read_Pico`、`date=Nov 17 2026`、`idf_ver=v6.1`。
- 字符串：`mogo.mantake.shop` OTA 路径、`mogo-XXXX` 热点前缀、`mogo-font.log`、
  `https://chopper1026.github.io/mogo-e4p/`，均与源码常量一致。

因此本仓库源码即该二进制的构建源，改动可直接编译回同一镜像布局。

## 3. 省电改动的出处 / Origin of the power changes

低功耗改造（运行时降频 + 无线失败退避）移植自 `mmmtex/read-pico-reader`
（kiikoread 的 S31 分支，commit `1a5ec78`，`docs/POWER.md`）：

- `CONFIG_PM_ENABLE` + 活动/空闲/推屏锁：300…320 MHz 活动、静止约 0.9 s 后 80 MHz、空闲轮询放宽到 20 ms；
  面板输出期间锁回最高主频；不启用 IDF 自动浅睡（`main/power/sleep.c` 的显式事务继续负责浅睡）。
- BLE 自动重连指数退避 4/8/16/32/60 s，链路真正建立才清零。
- 离线对时失败退避 5 → 60 min，成功或主动请求清零。

上游 mogo 已有自己的睡眠/诊断实现（`main/power/sleep.c`、`main/diagnostics/lock_sleep_trace.c`），
因此上游的 standby 统计与降频日志不再重复移植，仅保留降频与退避本身。

## 4. 许可 / License

本仓库按内容沿用上游各文件的既有许可（Apache-2.0 与按内容适用的第三方许可），
未修改既有授权条款。详见 [LICENSE](LICENSE) 与 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
