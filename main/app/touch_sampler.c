// F4 触摸采样任务实现。结构：静置期等待 FT6336U/CST836U INT 下降沿中断唤醒（附低频兜底），
// 按下期间保持 5ms 节拍续采并写入环形队列；主循环排空回放，兼顾防丢点与阅读静置省电。
// 队列采用"序号环 + 读者侧钳制"：写者只发布写序号 wr（release），读者维护私有读
// 序号 rd，发现 wr - rd 超过容量即钳制到 wr - LEN（等价丢最旧，最新边沿总在队尾
// 被保全）。err 帧不入队：芯片复位/唤醒窗口的 NACK 不构成输入事件，但下一帧会标记中断。
// / F4 touch sampler implementation: waits on INT falling-edge IRQ with low-rate fallback
// while idle, and samples at 5ms into an SPSC ring while pressed so edges survive refresh
// stalls without burning 200Hz I2C traffic during idle reading.

#include "touch_sampler.h"

#include <stdatomic.h>

#include "cpu_power.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define TS_TAG "touch_sampler"
#define TS_PERIOD_MS 5
#define TS_IDLE_WAIT_MS 100
#define TS_IDLE_FALLBACK_MS 500
#define TS_SLEEP_WAIT_MS 50
// 2 的幂；512 × 16B = 8KB .bss。512 帧 × 5ms = 2.56s，覆盖整刷 ~1528ms 与跨章
// 排版大部分窗口（方案 §3.1）。/ Power of two; 8KB static. 2.56s of coverage.
#define TS_QUEUE_LEN 512
#define TS_QUEUE_MASK (TS_QUEUE_LEN - 1)
#define TS_STACK_SIZE 3072  // 对齐 tdbeep 先例；调用深度仅 I2C 同步事务。
#define TS_PRIORITY 4       // 高于 book_prep(3)：跨章排版期间采样不被饿死；
                            // 与 OTA worker(4) 同优时间片轮转，双方每周期 ≤1ms。
#define TS_CORE 1           // 避开 core 0 的 WiFi/BT 高优任务。

static cst836u_handle_t s_tp;
static TaskHandle_t s_task;
static StaticSemaphore_t s_irq_sem_storage;
static SemaphoreHandle_t s_irq_sem;
static bool s_irq_ready;
static _Atomic(touch_sampler_wake_cb_t) s_wake_cb;
static atomic_uint s_wr;     // 写序号：写者单写（release 发布），读者 acquire 读。
static unsigned s_rd;        // 读序号：仅读者（主循环）访问，无需原子。
static touch_frame_t s_queue[TS_QUEUE_LEN];

static void IRAM_ATTR touch_irq_isr(void *arg) {
    (void)arg;
    BaseType_t hp = pdFALSE;
    if (s_irq_sem != NULL) {
        xSemaphoreGiveFromISR(s_irq_sem, &hp);
    }
    if (hp == pdTRUE) portYIELD_FROM_ISR();
}

static bool setup_touch_irq(cst836u_handle_t tp) {
    const gpio_num_t int_gpio = cst836u_int_gpio(tp);
    if (int_gpio == GPIO_NUM_NC) return false;
    if (s_irq_sem == NULL) {
        s_irq_sem = xSemaphoreCreateBinaryStatic(&s_irq_sem_storage);
    }
    if (gpio_set_intr_type(int_gpio, GPIO_INTR_NEGEDGE) != ESP_OK) return false;
    esp_err_t isr = gpio_install_isr_service(0);
    if (isr != ESP_OK && isr != ESP_ERR_INVALID_STATE) return false;
    if (gpio_isr_handler_add(int_gpio, touch_irq_isr, NULL) != ESP_OK) return false;
    return true;
}

static void notify_wake_cb(void) {
    touch_sampler_wake_cb_t cb = atomic_load_explicit(&s_wake_cb, memory_order_acquire);
    if (cb != NULL) cb();
}

static void sampler_task(void* arg) {
    (void)arg;
    cst836u_touch_t t;
    bool finger_down = false;
    bool interrupted = false;
    int64_t last_idle_poll_ms = 0;
    while (true) {
        if (cst836u_get_mode(s_tp) == CST836U_MODE_DEEPSLEEP) {
            if (finger_down) {
                finger_down = false;
                app_cpu_power_set_input_held(false);
            }
            if (s_irq_sem != NULL) {
                while (xSemaphoreTake(s_irq_sem, 0) == pdTRUE) {}
            }
            vTaskDelay(pdMS_TO_TICKS(TS_SLEEP_WAIT_MS));
            continue;
        }
        if (!finger_down && !interrupted && s_irq_ready && !cst836u_int_asserted(s_tp)) {
            const bool irq = xSemaphoreTake(s_irq_sem, pdMS_TO_TICKS(TS_IDLE_WAIT_MS)) == pdTRUE;
            while (xSemaphoreTake(s_irq_sem, 0) == pdTRUE) {}
            if (cst836u_get_mode(s_tp) == CST836U_MODE_DEEPSLEEP) continue;
            if (!irq && !cst836u_int_asserted(s_tp)) {
                const int64_t now_ms = esp_timer_get_time() / 1000;
                if (now_ms - last_idle_poll_ms < TS_IDLE_FALLBACK_MS) continue;
            }
        }
        // 按事务开始时间归属坐标，跨越落屏边界的读取仍属于旧画面。
        // Timestamp at read start so transactions spanning a display commit still belong to the old image.
        const int64_t sample_ms = esp_timer_get_time() / 1000;
        if (cst836u_read(s_tp, &t) == ESP_OK) {
            last_idle_poll_ms = sample_ms;
            if (t.touched || finger_down || interrupted) {
                unsigned wr = s_wr;  // 写者私有
                touch_frame_t* slot = &s_queue[wr & TS_QUEUE_MASK];
                slot->t_ms = sample_ms;
                slot->x = t.x;
                slot->y = t.y;
                slot->count = t.count;
                slot->touched = t.touched ? 1 : 0;
                slot->interrupted = interrupted;
                // release：保证帧数据先于序号对读者可见。
                atomic_store_explicit(&s_wr, wr + 1, memory_order_release);
                if (t.touched != finger_down) {
                    app_cpu_power_set_input_held(t.touched);
                    notify_wake_cb();
                } else if (interrupted) {
                    notify_wake_cb();
                }
            }
            finger_down = t.touched;
            interrupted = false;
        } else {
            interrupted = true;
            if (finger_down) {
                finger_down = false;
                app_cpu_power_set_input_held(false);
            }
        }
        if (finger_down || interrupted || !s_irq_ready || cst836u_int_asserted(s_tp)) {
            vTaskDelay(pdMS_TO_TICKS(TS_PERIOD_MS));
        }
    }
}

bool touch_sampler_start(cst836u_handle_t tp) {
    if (s_task != NULL) return true;
    if (tp == NULL) return false;
    s_tp = tp;
    s_irq_ready = setup_touch_irq(tp);
    atomic_init(&s_wr, 0);
    s_rd = 0;
    if (xTaskCreatePinnedToCore(sampler_task, "tsampler", TS_STACK_SIZE, NULL,
                                TS_PRIORITY, &s_task, TS_CORE) != pdPASS) {
        s_task = NULL;
        ESP_LOGE(TS_TAG, "sampler task create failed; loop falls back to direct read");
        return false;
    }
    ESP_LOGI(TS_TAG, "sampler on core %d prio %d active=%dms irq=%d queue=%d x %uB",
             TS_CORE, TS_PRIORITY, TS_PERIOD_MS, s_irq_ready ? 1 : 0, TS_QUEUE_LEN,
             (unsigned)sizeof(touch_frame_t));
    return true;
}

void touch_sampler_set_wake_cb(touch_sampler_wake_cb_t cb) {
    atomic_store_explicit(&s_wake_cb, cb, memory_order_release);
}

bool touch_sampler_active(void) {
    return s_task != NULL;
}

unsigned touch_sampler_pending(void) {
    unsigned wr = atomic_load_explicit(&s_wr, memory_order_acquire);
    unsigned rd = s_rd;
    if (wr - rd > TS_QUEUE_LEN) rd = wr - TS_QUEUE_LEN;
    return wr - rd;
}

bool touch_sampler_pop(touch_frame_t* out) {
    if (out == NULL || s_task == NULL) return false;
    unsigned wr = atomic_load_explicit(&s_wr, memory_order_acquire);
    unsigned rd = s_rd;
    const bool overrun = wr - rd > TS_QUEUE_LEN;
    if (overrun) rd = wr - TS_QUEUE_LEN;
    if (wr == rd) return false;
    *out = s_queue[rd & TS_QUEUE_MASK];
    out->interrupted |= overrun;
    s_rd = rd + 1;
    return true;
}
