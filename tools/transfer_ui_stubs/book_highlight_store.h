#pragma once
#include <stdint.h>
#include "esp_err.h"

static inline esp_err_t book_highlight_store_remove(const char *path) {
    (void)path;
    return ESP_OK;
}

static inline esp_err_t book_highlight_store_relocate(const char *old_path, const char *new_path,
                                                      uint32_t file_size, const char *new_title) {
    (void)old_path;
    (void)new_path;
    (void)file_size;
    (void)new_title;
    return ESP_OK;
}
