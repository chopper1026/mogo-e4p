#pragma once
#include <stdbool.h>
#include "app.h"
#include "settings.h"

static inline bool app_book_request_open(const char *path) { (void)path; return true; }
static inline bool app_image_request_open(const char *path) { (void)path; return true; }
static inline void app_files_request_folder(int folder) { (void)folder; }
static inline void app_book_request_manage(void) {}

#include <stddef.h>
bool app_book_reader_body_visible(void);
bool app_book_power_short_turns_page(void);
bool app_book_reader_keys_active(void);
app_redraw_t app_book_key_gesture(app_ctx_t *ctx, unsigned key, app_key_gesture_t gesture);
app_redraw_t app_book_remote_action(app_ctx_t *ctx, app_reader_key_action_t action);
bool app_book_resume_context(char *path, size_t capacity);
bool app_book_request_return_to_body(const char *path);

void app_book_cover_mode_changed(void);
void app_home_cover_mode_changed(void);
