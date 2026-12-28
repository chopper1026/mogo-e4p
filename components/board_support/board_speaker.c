// E4 Plus 外放，BH1098G 提供时钟。/ E4 Plus local speaker, clocked by BH1098G.
#include "board_speaker.h"
#include "board_hardware.h"
#include "driver/i2s_std.h"
#include "driver/uart.h"
#include "esp_timer.h"
#include <string.h>
#include <stdatomic.h>
#include "esp_attr.h"

static i2s_chan_handle_t tx;
static bool enabled;
static bool amp;
// 4 × 15 ms，内部 DMA 数据区占 7680 字节，网络预缓冲留在 PSRAM。
// 4 × 15 ms uses 7680 internal DMA bytes. Network prefetch stays in PSRAM.
enum { DMA_BLOCKS = 4 };
static atomic_uint sent;

static bool IRAM_ATTR on_sent(i2s_chan_handle_t chan, i2s_event_data_t *event, void *ctx) {
    atomic_fetch_add_explicit(&sent,1,memory_order_relaxed);
    return false;
}

static board_speaker_step_t failed_step;
board_speaker_step_t board_speaker_failed_step(void) { return failed_step; }

static esp_err_t failure(board_speaker_step_t step, esp_err_t err) {
    failed_step = step;
    return err;
}

static esp_err_t select_output(void) {
    uart_config_t cfg = {
        .baud_rate = 115200, .data_bits = UART_DATA_8_BITS, .stop_bits = UART_STOP_BITS_1,
        .parity = UART_PARITY_DISABLE, .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_DEFAULT,
    };
    const uart_port_t port = UART_NUM_1;
    if (uart_is_driver_installed(port)) return failure(SPEAKER_UART,ESP_ERR_INVALID_STATE);
    esp_err_t err = uart_driver_install(port, 1024, 0, 0, NULL, 0);
    if (err != ESP_OK) return failure(SPEAKER_UART,err);
    const char reset[] = "AT+RX=2\r\n", local[] = "AT+MODE=1\r\n";
    err = uart_param_config(port, &cfg);
    if (err != ESP_OK) goto done;
    err = uart_set_pin(port, 39, 38, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) goto done;
    if (uart_write_bytes(port, reset, sizeof(reset)-1) != sizeof(reset)-1) { err=ESP_FAIL; goto done; }
    vTaskDelay(pdMS_TO_TICKS(700));
    err = uart_flush_input(port);
    if (err != ESP_OK) goto done;
    if (uart_write_bytes(port, local, sizeof(local)-1) != sizeof(local)-1) { err=ESP_FAIL; goto done; }
    {
        char line[96] = {0};
        size_t used = 0;
        int64_t start = esp_timer_get_time();
        err = ESP_ERR_TIMEOUT;
        while (esp_timer_get_time()-start < 1500000) {
            char c;
            int n = uart_read_bytes(port, &c, 1, pdMS_TO_TICKS(30));
            if (n < 0) { err=ESP_FAIL; break; }
            if (!n) continue;
            if (c == '\r' || c == '\n' || used == sizeof(line)-1) { used = 0; continue; }
            line[used++] = c;
            line[used] = 0;
            if (strstr(line, "SET MODE 1")) { err = ESP_OK; break; }
        }
    }
done:
    if (err != ESP_OK) failure(err==ESP_ERR_TIMEOUT ? SPEAKER_MODE : SPEAKER_UART,err);
    uart_driver_delete(port);
    return err;
}

esp_err_t board_speaker_open(void) {
    if (tx) return failure(SPEAKER_I2S,ESP_ERR_INVALID_STATE);
    atomic_store(&sent,0);
    esp_err_t err = board_speaker_amp(false);
    if (err != ESP_OK) return failure(SPEAKER_AMP,err);
    err = select_output();
    if (err != ESP_OK) return err;
    i2s_chan_config_t ch = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_SLAVE);
    ch.dma_desc_num = DMA_BLOCKS;
    ch.dma_frame_num = BOARD_SPEAKER_BLOCK;
    ch.auto_clear_after_cb = true;
    i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(16000),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {.mclk = I2S_GPIO_UNUSED, .bclk = 42, .ws = 43, .dout = 44, .din = I2S_GPIO_UNUSED},
    };
    const i2s_event_callbacks_t callbacks = {.on_sent=on_sent};
    err = i2s_new_channel(&ch, &tx, NULL);
    if (err != ESP_OK) goto failed;
    err = i2s_channel_init_std_mode(tx, &std);
    if (err != ESP_OK) goto failed;
    err = i2s_channel_register_event_callback(tx, &callbacks, NULL);
    if (err != ESP_OK) goto failed;
    err = i2s_channel_enable(tx);
    if (err != ESP_OK) goto failed;
    enabled = true;
    return ESP_OK;
failed:
    failure(SPEAKER_I2S,err);
    board_speaker_close(false);
    return err;
}

esp_err_t board_speaker_write(const int16_t *pcm, size_t count, unsigned volume) {
    if (!enabled || !pcm || volume > 100) return failure(SPEAKER_WRITE,ESP_ERR_INVALID_ARG);
    int32_t slots[BOARD_SPEAKER_BLOCK * 2];
    const int32_t scale = (int32_t)(volume * volume * 65536u / 10000u);
    if (!amp) {
        esp_err_t err = board_speaker_amp(true);
        if (err != ESP_OK) return failure(SPEAKER_AMP,err);
        amp = true;
    }
    while (count) {
        size_t n = count > BOARD_SPEAKER_BLOCK ? BOARD_SPEAKER_BLOCK : count;
        for (size_t i = 0; i < n; ++i) slots[2*i] = slots[2*i+1] = pcm[i] * scale;
        size_t bytes = 0;
        esp_err_t err = i2s_channel_write(tx, slots, n * 8, &bytes, 150);
        if (err != ESP_OK || bytes != n*8) {
            return failure(SPEAKER_WRITE,err == ESP_OK ? ESP_FAIL : err);
        }
        pcm += n;
        count -= n;
    }
    return ESP_OK;
}

void board_speaker_close(bool drain) {
    // 正常结束时等最后一轮 DMA 送出。/ Drain the last DMA cycle on normal completion.
    if (drain && enabled && amp) {
        unsigned blocks = atomic_load(&sent);
        int64_t end = esp_timer_get_time();
        while (atomic_load(&sent)-blocks < DMA_BLOCKS && esp_timer_get_time()-end < 180000)
            vTaskDelay(pdMS_TO_TICKS(2));
        vTaskDelay(pdMS_TO_TICKS(15));
    }
    if (tx && board_speaker_amp(false) != ESP_OK) (void)board_speaker_amp(false);
    amp = false;
    if (enabled) i2s_channel_disable(tx);
    if (tx) i2s_del_channel(tx);
    enabled = false;
    tx = NULL;
}
