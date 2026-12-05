/*
 * 中文：S31 双核读写 Flash 挂起缓存期间，IDF 6.1 的 spi_flash_op_block_func 在另一核
 * 自旋等待前未关闭本核分支预测器，导致 Core 1 预取 Flash 触发 Cache access error。
 * 通过链接器包装 esp_intr_noniram_disable/enable，在两核关闭非 IRAM 中断进入缓存关闭
 * 窗口时同步关闭并在恢复中断前重开本核分支预测器，不修改安装的 SDK。
 * English: During dual-core S31 flash cache-off windows, IDF 6.1's spi_flash_op_block_func
 * leaves the parked core's branch predictor enabled, allowing speculative Flash fetches to
 * trigger Core 1 Cache access errors. Wrap esp_intr_noniram_disable/enable to disable and
 * restore the local core's branch predictor across cache-off windows without editing the SDK.
 *
 * 冻结：仅限内部 IRAM 代码，不得访问 Flash/PSRAM、分配内存或调用非 IRAM 函数。
 * Frozen: Internal IRAM only; never touch Flash/PSRAM, allocate memory, or call non-IRAM code.
 */
#include "esp_attr.h"
#include "esp_cpu.h"
#include "soc/soc_caps.h"

void __real_esp_intr_noniram_disable(void);
void __real_esp_intr_noniram_enable(void);

void IRAM_ATTR __wrap_esp_intr_noniram_disable(void) {
    __real_esp_intr_noniram_disable();
#if SOC_BRANCH_PREDICTOR_SUPPORTED
    esp_cpu_branch_prediction_disable();
#if defined(__riscv)
    __asm__ __volatile__("fence" ::: "memory");
#endif
#endif
}

void IRAM_ATTR __wrap_esp_intr_noniram_enable(void) {
#if SOC_BRANCH_PREDICTOR_SUPPORTED
    esp_cpu_branch_prediction_enable();
#endif
    __real_esp_intr_noniram_enable();
}
