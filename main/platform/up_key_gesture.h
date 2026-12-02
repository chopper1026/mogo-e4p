#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "settings.h"

#define UP_KEY_POLL_MS 30
#define UP_KEY_LONG_MS 1000
#define UP_KEY_DOUBLE_MS 340

typedef struct {
    int64_t down_ms, released_ms;
    bool down, pending, wait_release;
} up_key_gesture_state_t;

/// 跨输入边界丢弃未完成的手势，按住时先等松开。/ Discard partial gestures across input boundaries; wait for release if held.
static inline void up_key_gesture_cancel(up_key_gesture_state_t *state) {
    if (state->down) state->wait_release = true;
    state->down = state->pending = false;
}

/// 阅读与浅睡共用上键判定；APP_KEY_GESTURES 表示本次没有动作。/ Share Up recognition between active and locked states; APP_KEY_GESTURES means no action.
static inline app_key_gesture_t up_key_gesture_feed(up_key_gesture_state_t *state, int64_t now_ms,
                                                    bool pressed, bool double_bound) {
    if (state->wait_release) {
        if (!pressed) state->wait_release = false;
        return APP_KEY_GESTURES;
    }
    if (pressed && !state->down) {
        state->down = true;
        state->down_ms = now_ms;
    }
    if (state->down) {
        const int64_t elapsed = now_ms - state->down_ms;
        if (elapsed >= UP_KEY_LONG_MS) {
            state->down = state->pending = false;
            state->wait_release = pressed;
            return APP_KEY_HOLD;
        }
        if (pressed) return APP_KEY_GESTURES;
        state->down = false;
        if (elapsed >= UP_KEY_POLL_MS) {
            if (!double_bound) {
                state->pending = false;
                return APP_KEY_SINGLE;
            }
            if (state->pending && now_ms - state->released_ms <= UP_KEY_DOUBLE_MS) {
                state->pending = false;
                return APP_KEY_DOUBLE;
            }
            const bool previous = state->pending;
            state->pending = true;
            state->released_ms = now_ms;
            return previous ? APP_KEY_SINGLE : APP_KEY_GESTURES;
        }
    }
    if (state->pending && now_ms - state->released_ms > UP_KEY_DOUBLE_MS) {
        state->pending = false;
        return APP_KEY_SINGLE;
    }
    return APP_KEY_GESTURES;
}
