#pragma once
#include "epdiy.h"
#include <stdbool.h>

/// 确认框按钮与点击共用的边界。/ Button bounds shared with hit testing.
extern const EpdRect ui_backup_cancel, ui_backup_accept;
/// 淡化竖屏背景并绘制确认框。/ Fade the portrait page and paint the confirmation.
void ui_backup_confirm(uint8_t *fb, bool restore);
