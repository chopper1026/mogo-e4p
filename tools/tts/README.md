# 小米 MiMo 听书 / MiMo read-aloud

本地 E4 Plus 实验功能，默认关闭，公开发布构建禁用。配置完成后阅读器通过 Wi-Fi 直连小米，无需电脑。
Local E4 Plus builds only. After setup the device connects to Xiaomi over Wi-Fi without a computer.

## 设置与使用 / Setup and playback

1. 在 Mac 运行 `tools/tts/set-mimo-key.command` 将个人 API Key 保存到钥匙串。不要把密钥放在源码、构建参数或日志中。
2. 在阅读器打开「文件管理 → USB传输」，核对 Mac 上的 TF 卡卷名。执行 `python3 -I tools/tts/write-mimo-key.py "/Volumes/实际卷名"`，按系统提示允许读取钥匙串。脚本只在指定外置 USB FAT 卷根目录新建 `mimo.key` 并回读核对，文件已存在时停止。弹出卷再退出传输。
3. 连上 Wi-Fi，校准时间。打开有可提取文字的书，点屏幕中间 → 更多 → 听书。中文可选茉莉、冰糖、苏打、白桦，英文可选 Chloe、Mia、Milo、Dean。「默认」使用小米集群的 `mimo_default`。初始选中茉莉，音量为 40%。
4. 点「开始朗读」后自动回到正文。阅读器将正文分段发给小米，最多提前准备下一页。音频播放至页末时，沿用阅读器的翻页、换章和进度保存逻辑，到书末停止。可随时按 − 或 + 调节音量，每次 10 个百分点，范围 0% 到 100%。静音仍会请求合成。重新进入「更多 → 听书」可调音或停止。收起面板继续播放，点「停止朗读」、手动翻页、退出书籍或锁屏取消后续合成。已发出的请求无法撤回，停止后可换音色。

**密钥在卡上为明文**，能读卡的人也能使用它。不要分享卡、导出密钥或连同卡内容一起备份。卡丢失时请在小米平台撤销密钥。请先核对[官方价格](https://mimo.mi.com/docs/zh-CN/price/pay-as-you-go)，限免可能结束。

The macOS scripts store a personal key in Keychain and copy it to a selected USB card as plaintext. Revoke the key if the card is lost. Start returns to the text and streams to Xiaomi with up to one page of lookahead. Playback turns pages and continues across chapters. Closing the panel keeps playback active. Stop before switching voices. Muting does not cancel synthesis.

## 开发验证 / Development

在 ESP-IDF 6.1.0、ESP32-S31 环境使用独立配置，开启 `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE` 和 `CONFIG_MBEDTLS_HAVE_TIME_DATE`。
Use a dedicated configuration with the CA bundle and certificate expiry checks enabled.

```sh
idf.py --preview -B build/tts-direct -DSDKCONFIG="$PWD/build/tts-direct-sdkconfig" -DMOGO_TTS=ON build
python3 tools/tts/host_test.py
python3 tools/run_reader_baseline.py tts network_route network_http fullscreen_navigation controls architecture ota
```

[小米预置音色文档](https://mimo.mi.com/docs/zh-CN/quick-start/usage-guide/audio/speech-synthesis-v2.5)对应 `mimo-v2.5-tts`。通过 HTTPS 获取 SSE，逐消息解码 PCM16，24 kHz 转 16 kHz 时跨消息保留滤波状态。设备先在静音状态分配 I²S 和 DMA，外放准备成功后才发出请求。首次写入才打开功放。设备同时合成至多两段，按原文顺序将音频块放入循环队列，首播通常预缓冲约 12 秒音频，缓冲耗尽时争取重新积累约 8 秒。等翻页才能继续时允许提前播放。播放期间暂时关闭 Wi-Fi 省电，结束恢复。如果网络持续慢于实时播放或需加载新章节，仍可能等待。宿主测试用模拟响应，不验证真机联网、播放音质或屏幕反馈。
Speaker initialization precedes synthesis. Up to two requests may overlap. Responses play in text order. Startup normally waits for about 12 seconds of audio. Host tests cover simulated SSE and PCM conversion. Check Wi-Fi, audio and the display separately on hardware.

同一排版内，若页末一句没有读完，系统会尝试把它与下一页开头合成一次请求。每次请求最多 120 个字符，优先在句末分段。跨页句按文字比例估算画面切换点，主任务通常有约 0.4 秒提前量。超长句、跨章、跨排版切片或下一页不可预读时，仍可能断句或等待。界面未确认页码时暂停，避免接着读错页。

With an adjacent page available, the reader combines an unfinished sentence across the page boundary when it fits in a 120-character request. Display timing is approximate. Very long sentences, unavailable pages and chapter changes may still interrupt speech.
