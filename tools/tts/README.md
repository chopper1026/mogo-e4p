# 小米 MiMo 听书 / MiMo read-aloud

E4 Plus 普通构建和后续发布构建均包含听书。固件不附带 API Key，用户配置后可通过 Wi-Fi 直连小米。已发布的旧版请以各自的更新说明为准。
Standard and public builds include read-aloud. Supply your own API key to connect to Xiaomi over Wi-Fi. Check the release notes for previously published versions.

## 设置与使用 / Setup and playback

1. 在「设置 → 连接 → 小米听书密钥」打开配置页，也可以从未配置密钥的听书播放器进入。网页使用 HTTP，仅在可信网络中操作。也可在 Mac 运行 `tools/tts/set-mimo-key.command` 将个人 API Key 保存到钥匙串。不要把密钥放在源码、构建参数或日志中。
2. 如使用 Mac 写卡，在阅读器打开「文件管理 → USB传输」，核对 Mac 上的 TF 卡卷名。执行 `python3 -I tools/tts/write-mimo-key.py "/Volumes/实际卷名"`，按系统提示允许读取钥匙串。脚本只在指定外置 USB FAT 卷根目录新建 `mimo.key` 并回读核对，文件已存在时停止。弹出卷再退出传输。
3. 连上 Wi-Fi，校准时间。打开有可提取文字的书，点屏幕中间 → 更多 → 听书。中文可选茉莉、冰糖、苏打、白桦，英文可选 Chloe、Mia、Milo、Dean。「默认」使用小米集群的 `mimo_default`。初始选中茉莉，音量为 40%。
4. 点播放器中央的播放键开始。正文会分段发给小米，最多预读下一页。发往小米前会自动净化精排文本，剥离会误触内联标签的括号、`U+FFFC` 图片占位符、纯符号分隔行、框线与屏蔽块（如 `███` 跳过留短停顿），不改动原始页偏移。返回正文后继续播放，手动翻页会在翻页操作结束后从新页续播。暂停会释放外放和联网资源，再次播放从当前句开始，可能重读句首。切换音色或排版变化也可能重新合成。可定时暂停或在本章末暂停。
5. 音量可按 10 个百分点增减，范围 0% 到 100%。静音仍会请求合成。倍速支持 0.8×、1.0×、1.25×、1.5×、1.75×、2.0× 六档（默认 1.0×），由本机 16 kHz 定点变速不变调实时处理，播放中切换即时生效且不重发网络请求。点「关闭」、退出书籍或锁屏取消后续请求。已发送的请求无法撤回。防误触待机仍继续听书。

**密钥在卡上为明文**，能读卡的人也能使用它。不要分享卡、导出密钥或连同卡内容一起备份。卡丢失时请在小米平台撤销密钥。请先核对[官方价格](https://mimo.mi.com/docs/zh-CN/price/pay-as-you-go)，限免可能结束。

Use the device key setup page only on a trusted network. The macOS scripts can also copy a personal key from Keychain to the TF card. The file is plaintext. Revoke the key if the card is lost. Tap Play to start sharing text with Xiaomi. The reader prepares at most one page ahead. Returning to the book keeps playback active. Pause releases audio and Wi-Fi resources. Resuming can repeat the current phrase. Muting does not cancel synthesis.

## 开发验证 / Development

按[本机环境约束](../../docs/ONBOARDING.md#本机环境硬约束--local-environment-hard-rules)激活 ESP-IDF 6.1 和 Python 3.13。普通构建已包含播放器、外放驱动和配置页。使用完整 CA 包并校验证书有效期。设备时间错误时请先校时。
Follow the local toolchain checks. Normal builds include the player, speaker driver and setup page with full CA and certificate date checks. Correct the device clock before use.

```sh
idf.py --preview build
python3 tools/run_reader_baseline.py tts orientation turn transfer_assets transfer_storage transfer_memory network_route network_http fullscreen_navigation controls architecture ota
```

[小米预置音色文档](https://mimo.mi.com/docs/zh-CN/quick-start/usage-guide/audio/speech-synthesis-v2.5)对应 `mimo-v2.5-tts`。通过 HTTPS 获取 SSE，逐消息解码 PCM16，24 kHz 转 16 kHz 时跨消息保留滤波状态；播放任务按当前倍速（`tts_speed.c`）在 16 kHz 上执行定点基音周期重叠相加（1.0× 直通），高倍速时按倍速放大预读水位与翻页提前量以保持等价墙钟余量。Wi-Fi 等待和静音外放准备并行。I²S、DMA 和网络均就绪后才开始双路合成，首次写入才开启功放。每路按需申请 600 ms 的音频分片，队列按原文次序传递引用。已播放的分片由协调任务回收。首次通常积累 6 秒语音，若合成这部分耗时达到 9 秒则扩大至 12 秒。短页已入队时可提前起播。耗尽后争取重新积累约 8 秒。常规情况下，队列低于 18 秒时补充一路，低于 9 秒时可并行使用第二路。慢网保护启用后，两个阈值提高至 24 秒和 18 秒。正常网络下，跨页句已在合成时，队列低于 6 秒且连同该句暂存样本不足 9 秒才追加并发请求。阈值只决定何时发起请求，已在途的响应可使队列继续增长。试播验证只开一路并使用独立的短缓冲。结束后恢复原有 Wi-Fi 省电设置。

Muted speaker setup overlaps the Wi-Fi wait. Start after about 6 seconds of buffered speech, or 12 seconds if the first 6 seconds took at least 9 seconds to arrive. The refill target after starvation is about 8 seconds. Complete short pages can play earlier. The two workers use 600 ms slabs and trigger on queue depth. On a normal link, a split phrase delays the next parallel request until the queue is below 6 seconds and queued plus staged audio is below 9 seconds. In-flight requests can temporarily exceed these thresholds.

同一排版内，若页末一句没有读完，系统会尝试把它与下一页开头合成一次请求。每次请求最多 120 个字符，优先在句末分段。跨页句按文字比例估算画面切换点，在本页已播放约 0.8 秒且相邻页已经预读时，最多提前约 0.8 秒通知主任务翻页。短页和未预读的页界保留最多约 0.4 秒提前量。到达页界仍须确认下一页文字一致才能继续。超长句、跨章、跨排版切片或下一页不可预读时，仍可能断句或等待。界面暂时不能确认翻页时，播放器在页末等待。连续受阻 30 秒或候选页准备失败时自动暂停。重新排版后核对当前和已预读页面，文字发生变化时从新的页面重新开始。

With an adjacent page available, the reader combines an unfinished sentence across the page boundary when it fits in a 120-character request. Prefetched turns get up to about 0.8 seconds of lead after the current page has played for that long. Short pages and unprepared turns keep the shorter lead of up to about 0.4 seconds. Display timing is approximate. Very long sentences, unavailable pages and chapter changes may still interrupt speech.
