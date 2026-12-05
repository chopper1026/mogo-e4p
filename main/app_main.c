/*
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: Apache-2.0
 *
 * 用户修订：硬件前建立持久化启动保护；深睡恢复入口先消费再开书，中断图书进入可操作恢复页。
 * User revision: persist startup protection before hardware; consume deep-sleep checkpoints before opening books, and show an operable recovery page after interrupted opening.
 * 只做开机装配：拉起板级硬件、读设置、定 VCOM、放开机图、开字体；
 * 未标定则先拦住进设定页。然后把控制权交给 app_loop。
 *
 * Boot wiring only: board init, settings, PMU RTC restore, VCOM, splash, fonts. If VCOM
 * is unset, the factory page blocks first. Then control goes to app_loop.
 */

#include <stdint.h>
#include <stdio.h>
#include <sys/time.h>
#include <time.h>

#include "app_loop.h"
#include "app_setup.h"
#if CONFIG_APP_LOCK_SLEEP_TRACE
#include "lock_sleep_trace.h"
#endif
#include "ui_builtin_image.h"
#include "ui_wake_text.h"
#include "app_content_open.h"
#include "boot_state.h"
#include "lock_pin.h"
#include "ttf_font.h"
#include "book_store.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "board_sd.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <sys/stat.h>
#include "app_registry.h"
#include "display.h"
#include "display_refresh.h"
#include "epd_highlevel.h"
#include "epd_test.h"
#include "epdiy.h"
#include "esp_log.h"
#include "frontlight.h"
#include "ota_update.h"
#include "pmu_selftest.h"
#if defined(CONFIG_IDF_TARGET_ESP32S3)
#include "soc/rtc_cntl_reg.h"
#endif
#include "board_hardware.h"
#include "board_crashlog.h"
#include "board_init.h"
#include "device_power.h"
#include "pmu_protocol.h"
#include "haptics.h"
#include "settings.h"
#include "sleep.h"
#include "ttf_font.h"
#include "usb_storage.h"
#include "app_font_context.h"
#include "ui_kit.h"
#include "vcom_setup.h"
#include "cellular_service.h"
#include "network_service.h"
#include "theme_bg_service.h"
#include "weather_bg_service.h"
#include "memory_manager.h"
#include "app_lifecycle.h"
#include "system_log.h"
#include "power_policy.h"

static const char* TAG = "read_pico";
extern const app_desc_t app_boot_recovery;

// 软复位保留有效的 S3 RTC；断电才用 PMU 的实时秒和毫秒恢复。
// Retain a valid S3 RTC across soft reset; restore fresh PMU seconds and milliseconds after power loss.
static void restore_time_from_pmu(void) {
    struct timeval current;
    if (gettimeofday(&current, NULL) == 0 && current.tv_sec >= 1704067200 &&
        current.tv_sec <= 4102444799U) return;
    if (device_power_cmd(PMU_CMD_TIME_GET, NULL, 0) != ESP_OK) return;
    const pmu_snapshot_t *pmu = device_power_get();
    if (!pmu || !pmu->time_ok || !pmu->time_synced || pmu->unix_millis >= 1000 ||
        pmu->unix_sec < 1704067200 || pmu->unix_sec > 4102444799U) return;
    struct timeval tv = {.tv_sec = (time_t)pmu->unix_sec, .tv_usec = pmu->unix_millis * 1000};
    if (settimeofday(&tv, NULL) == 0) ESP_LOGI(TAG, "system clock restored from PMU");
}

// 已标定则开机读一次喂给 epdiy。未标定先用板级默认出开机图，随后拦住进标定页。
// Load VCOM once when set. Otherwise keep the board default for the splash,
// then gate into the setup page.
static bool resolve_vcom_at_boot(int *mv_out) {
    int mv = 0;
    for (int i = 0; i < 3; i++) {
        if (device_power_vcom_get(&mv) == ESP_OK) {
            epd_set_vcom((uint16_t)mv);
            if (mv_out) *mv_out = mv;
            ESP_LOGI(TAG, "panel VCOM loaded from PMU");
            return true;
        }
    }
    if (mv_out) *mv_out = 0;
    ESP_LOGW(TAG, "panel VCOM unset, keeping board default until setup");
    return false;
}

// 压缩资源声明的原始像素长度必须匹配面板。/ The compressed resources' declared raw pixel lengths must match the panel.
static bool images_match_panel(void) {
    size_t lock_size = ui_builtin_image_size(UI_BUILTIN_IMAGE_LOCK);
    size_t loading_size = ui_builtin_image_size(UI_BUILTIN_IMAGE_LOADING);
    size_t expected = (size_t)epd_width() * epd_height() / 2;
    if (lock_size == expected && loading_size == expected) return true;
    ESP_LOGE(
        TAG, "Image size mismatch: lock %u loading %u expected %u",
        (unsigned)lock_size, (unsigned)loading_size, (unsigned)expected
    );
    return false;
}

// 字形失败同时写入 RTC 面包屑与系统日志关键保留环，不再在绘制线程直接阻塞写 TF 根目录。
// Record glyph failures into RTC breadcrumbs and the system-log critical ring instead of blocking render threads with direct TF writes.
static void glyph_failure_note(uint32_t codepoint, int gid, int pixel_height,
                               ttf_font_failure_t reason) {
    static unsigned logged;
    if (logged >= 8) return;
    ++logged;
    const char *why = reason == TTF_FONT_FAIL_EMPTY ? "empty" :
                      reason == TTF_FONT_FAIL_ALLOC ? "alloc" :
                      reason == TTF_FONT_FAIL_RETRY_OK ? "retry" : "read";
    rp_crash_log("glyph %04X g%d %s", (unsigned)codepoint, gid, why);
    system_log_critical("FONT_GLYPH", "glyph=U+%04X gid=%d px=%d reason=%s free=%uKB font=%s",
                        (unsigned)codepoint, gid, pixel_height, why,
                        (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) / 1024),
                        ttf_font_path());
}

// 定时关机关机图与锁屏缓存不同；冷启动总是从一次物理清白重建基准。
// The timed-shutdown image differs from the lock cache; rebuild the optical baseline with one clear at boot.
static void present_boot_frame(EpdiyHighlevelState *hl, uint8_t *framebuffer, bool resuming) {
    epd_poweron();
    if (!resuming) board_i2c_census_take();
    epd_hl_set_all_white(hl);
    (void)ui_builtin_image_draw(framebuffer, UI_BUILTIN_IMAGE_LOADING);
    update_display_boot_frame(hl);
}

void app_main(void) {
    // 共享 TF 卡期间复位后，先把内部 PHY 交回串口，再清理已用完的 BOOT 请求。
    // Reclaim Serial/JTAG after a reset during card sharing, then clear the served BOOT request.
    usb_storage_phy_init();
#if defined(CONFIG_IDF_TARGET_ESP32S3)
    // S3 专用：清掉 ROM 下载模式标志，避免共享 USB PHY 后复位进下载。
    // S3 only: clear the ROM download-boot flag after sharing the USB PHY.
    REG_CLR_BIT(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
#endif

    const esp_reset_reason_t reset = esp_reset_reason();
#if CONFIG_APP_LOCK_SLEEP_TRACE
    lock_sleep_trace_boot();
#endif
    ESP_LOGI(TAG, "startup reset=%d stack=%u", (int)reset, (unsigned)uxTaskGetStackHighWaterMark(NULL));
    app_settings_init();
    mm_init();
    mm_set_clean_callback(app_lifecycle_memory_clean);
    // 在大缓冲和字体之前读取小型锁屏设置；读取失败不阻塞，之后的检查仍可重试。
    // Read the tiny lock setting before large buffers/fonts; keep failures nonblocking and let subsequent checks retry.
    (void)lock_pin_enabled();
    pico_boot_init(reset == ESP_RST_PANIC || reset == ESP_RST_INT_WDT ||
                   reset == ESP_RST_TASK_WDT || reset == ESP_RST_WDT);
    // 系统日志在设置与启动恢复状态就绪后尽早挂载，保证板级初始化和上次崩溃现场全部入账。
    // Start system logging right after settings and boot recovery init so board bring-up and prior crash forensics are captured.
    system_log_init(app_settings_sys_log());
    system_log_set_context("boot", "board_init");

    board_handle_t hw;
    if (board_init(&hw) != ESP_OK) return;
    theme_bg_service_init();
    weather_bg_service_init();
    // 马达能力与定时器在板级就绪后建立；开关/强度已由设置初始化写入。
    // / Set up the motor timer once the board is ready; settings init already applied switch and intensity.
    haptics_init();
    // 电量校准日志按设置启动；后台 NVS 检查点先挂显示 Flash 互斥锁，默认关闭时不创建 batt.log，也不打印 batt 行。
    // Register display flash exclusion for background NVS checkpoints, then start battery logging per settings (off creates no batt.log or batt lines).
    device_power_set_flash_guard(epd_flash_begin, epd_flash_end);
    device_power_set_batt_log(app_settings_batt_log());
    // 前光在板级初始化里已挂好 LEDC；这里按 NVS 恢复用户状态并平滑渐亮，早于首帧。
    // The board step already wired LEDC; restore the user state with a gentle fade-in before the first frame.
    const bool fl_on = app_settings_frontlight_on();
    const uint8_t fl_bri = app_settings_frontlight_brightness();
    const uint8_t fl_cct = app_settings_frontlight_cct();
    esp_err_t fl_err = frontlight_apply_fade(fl_on, fl_bri, fl_cct);
    if (fl_err != ESP_OK && fl_err != ESP_ERR_NOT_SUPPORTED) {
        ESP_LOGW(TAG, "frontlight restore %s", esp_err_to_name(fl_err));
    } else if (fl_err == ESP_OK) {
        ESP_LOGI(TAG, "frontlight on=%d brightness=%u cct=%u", (int)fl_on,
                 (unsigned)fl_bri, (unsigned)fl_cct);
    }
    rp_boot_mark("hw");
    // 硬件就绪后再启用运行时降频：之后的渲染/推屏由显示出口的推屏锁回到最高主频，
    // 开机首帧与界面装配仍按满频完成。
    // Enable runtime frequency scaling once the hardware is up; rendering and panel output
    // regain the max frequency through the display render lock, and boot stays at full speed.
    app_power_policy_init();
    if (hw.pmu_ready) restore_time_from_pmu();
    int vcom_mv = 0;
    const bool vcom_ok = resolve_vcom_at_boot(&vcom_mv);
    rp_boot_mark("vcom");
    pmu_selftest_bind(hw.sensor);
    app_sleep_bind(hw.touch, hw.sensor);

#if CONFIG_MOGO_EPD_TEST_PATTERN
    // bring-up：先验证面板/总线/电源，再进正常 UI。
    // Bring-up: validate panel, bus and rails before entering the normal UI.
    epd_test_run(&hw.hl, hw.framebuffer);
#endif

    if (!images_match_panel()) return;

    EpdiyHighlevelState hl = hw.hl;
    uint8_t* framebuffer = hw.framebuffer;

    const bool resuming = pico_boot_has_resume();
    present_boot_frame(&hl, framebuffer, resuming);
    system_log_log_boot_hardware(vcom_mv, vcom_ok);
    // 恢复时立刻在屏幕中心贴硬编码「恢复中」位图，只推这一块给出可感知进度；开书与首帧随后盖掉它。
    // On resume blit the hardcoded "recovering" hint at center and push only that rect for instant feedback; the book open and first frame overwrite it.
    if (resuming) {
        epd_poweron();
        ui_wake_text_draw(framebuffer);
        EpdRect wake_area;
        if (ui_wake_text_area(&wake_area))
            guard_draw_result(&hl, display_refresh_area(&hl, DISPLAY_REFRESH_DETAIL, wake_area, DISPLAY_REFRESH_DEFAULT));
    }
    rp_boot_mark("splash");

    ttf_font_set_failure_hook(glyph_failure_note);
    // 直接续读不先加载整份系统字体；密码验证仍先使用所选系统字体。
    // Direct reader resume skips loading the whole system face first; PIN authentication still uses the selected UI face.
    if(!resuming || lock_pin_enabled())app_font_activate_system();
    else (void)ttf_font_open_builtin();
    rp_boot_mark("font");

    if (!hw.touch_ready) {
        ESP_LOGE(TAG, "No touch controller, UI cannot run");
        return;
    }

    if (hw.pmu_ready && !vcom_ok) {
        vcom_setup_run(&hl, framebuffer, hw.touch);
    }

    // 硬件、显示、触摸与必要的出厂设置均成功后确认新槽。
    // Confirm a new slot only after hardware, display, touch, and required setup succeed.
    pico_ota_confirm_running();

    app_lock_boot_gate(&hl, hw.touch, hw.sensor);
    rp_boot_mark("lock");
    const app_desc_t *first = app_home_page();
    pico_resume_t resume = {0};
    if (pico_boot_take_resume(&resume)) {
        if (!resume.reader) first = app_at(resume.tab);
        else {
            // 挂载等待有界；恢复入口已消费，无卡或资源失败不会反复自动开书。
            // Bound mount waiting after consuming the checkpoint; absent media or failed resources cannot auto-open in a loop.
            if (!strncmp(resume.path, "/sdcard/", 8)) {
                board_sd_info_t info;
                for (unsigned wait = 0; wait < 150 && board_sd_get_info(&info) == ESP_ERR_NOT_FINISHED; ++wait)
                    vTaskDelay(pdMS_TO_TICKS(20));
            }
            if (!strncmp(resume.path, "/flash/books/", 13) && !book_store_flash_ready()) {
                book_store_root_t roots[BOOK_STORE_ROOT_MAX]; int count;
                (void)book_store_roots(roots, &count);
            }
            struct stat st;
            if (!stat(resume.path, &st) && S_ISREG(st.st_mode) &&
                app_book_request_resume(resume.path)) first = app_at(1);
        }
    }
    char interrupted[PICO_BOOT_PATH_MAX];
    if (pico_boot_interrupted_book(interrupted, sizeof(interrupted))) first = &app_boot_recovery;
    if (first == app_home_page() && !pico_boot_recovery() && app_setup_step() != SETUP_DONE)
        first = app_setup_start(APP_SETUP_RESUME);
    if(resuming && !lock_pin_enabled()) {
        if(first==app_at(1) && resume.reader)app_font_activate_reading();
        else app_font_activate_system();
    }
    rp_boot_mark("resume");
    // 定时关机后的恢复也是解锁转场；锁屏帧校验通过时前后帧与面板一致，首张目标页走差分GC16（正常36相），
    // 省掉完整48相；只有帧缓存失效（走开机图）时才保留完整48相清残影。
    // Resume after timed power-off is an unlock transition; when the lock frame validated, both frame
    // references match the panel so the first target page can use a differential GC16 (normal 36-phase
    // table) and skip the complete 48-phase output. Only a missed frame cache (splash path) keeps 48-phase.
    // 开机图路径同样要一次干净首帧，但不必整屏 48 相：只驱动变化像素的整屏 GC16 没有整屏黑闪。
    // The splash path also needs one clean first frame, but not a whole-screen 48-phase output: a
    // differential whole-screen GC16 avoids the whole-screen black flash.
    if (resuming && !restored_lock) display_request_diff_refresh();
    app_loop_run(&(app_loop_config_t){
        .hl = &hl,
        .fb = framebuffer,
        .acc = hw.sensor,
        .tp = hw.touch,
        .sensor_ready = hw.sensor_ready,
        // 用户修订：深睡一次性恢复上次阅读或主页面；异常启动安全回首页。
        // User revision: resume the last reader/main tab once after deep sleep; abnormal starts safely enter Home.
        .first_app = first,
    });
}
