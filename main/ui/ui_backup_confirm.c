#include "ui_backup_confirm.h"
#include "ui_kit.h"

const EpdRect ui_backup_cancel = {95,709,232,78};
const EpdRect ui_backup_accept = {347,709,242,78};

void ui_backup_confirm(uint8_t *fb, bool restore) {
    // 两个 4 位像素分别提亮，保持原白底。/ Lighten both packed pixels, preserving white.
    for (size_t i = 0; i < (size_t)epd_width() * epd_height() / 2; ++i)
        fb[i] = 0x88 | ((fb[i] >> 1) & 0x77);
    const EpdRect frame = {58,448,568,374};
    ui_fill_round_rect_raw(fb, frame, 32, UI_GRAY_WHITE);
    ui_draw_control_frame(fb, frame, 32, UI_GRAY_BLACK);
    ui_fill_round_rect_raw(fb, (EpdRect){95,485,58,58}, 17, 0xe0);
    // 导出向上，导入向下。/ Up for export, down for import.
    const int tip = restore ? 520 : 497;
    ui_fill_rect_fast((EpdRect){122,497,4,24}, 0, fb);
    for (int i = 0; i <= 10; ++i) {
        int y = tip + (restore ? -i : i);
        ui_fill_rect_fast((EpdRect){122-i,y-2,4,4}, 0, fb);
        ui_fill_rect_fast((EpdRect){122+i,y-2,4,4}, 0, fb);
    }
    ui_fill_rect_fast((EpdRect){106,529,36,4}, 0, fb);
    ui_fill_rect_fast((EpdRect){106,522,4,8}, 0, fb);
    ui_fill_rect_fast((EpdRect){138,522,4,8}, 0, fb);
    ui_text_box(fb, (EpdRect){174,485,422,58}, 32, restore ? "从 TF 卡恢复？" : "保存到 TF 卡？",
                EPD_DRAW_ALIGN_LEFT, false);
    const char *lines[] = {
        restore ? "将覆盖本机设置与阅读记录。" : "将导出设置与阅读记录。",
        restore ? "已保存的 WiFi 网络会合并。" : "卡上的同名备份会被覆盖。",
        restore ? "书籍和字体不受影响。" : "备份含明文 WiFi 密码，请妥善保管。"
    };
    for (int i = 0; i < 3; ++i)
        ui_text_box(fb, (EpdRect){96,561+42*i,494,42}, 24, lines[i], EPD_DRAW_ALIGN_LEFT, false);
    ui_draw_control_frame(fb, ui_backup_cancel, 22, UI_GRAY_BLACK);
    ui_fill_round_rect_raw(fb, ui_backup_accept, 22, UI_GRAY_BLACK);
    ui_text_box(fb, ui_inset_rect(ui_backup_cancel, 8), 26, "取消", EPD_DRAW_ALIGN_CENTER, false);
    ui_text_box(fb, ui_inset_rect(ui_backup_accept, 8), 26, restore ? "确认恢复" : "确认保存", EPD_DRAW_ALIGN_CENTER, true);
}
