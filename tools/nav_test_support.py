"""底栏宿主夹具，使用固件图块与绘制函数。/ Exercise firmware tiles and drawing functions on the host."""
from pathlib import Path

from home_cover_cache_host_test import function

ROOT = Path(__file__).resolve().parents[1]


def nav_source():
    settings = (ROOT / "main/settings/settings.h").read_text()
    start = settings.rindex("typedef enum {", 0, settings.index("} app_nav_theme_t;"))
    end = settings.index("} app_nav_background_t;") + len("} app_nav_background_t;")
    nav = (ROOT / "main/ui/ui_nav.c").read_text()
    source = settings[start:end] + '\n#include "ui_packed_art.h"\n'
    source += nav[nav.rindex("typedef struct", 0, nav.index("} nav_tile_t;")):nav.index("static bool paint_nav_tile")]
    source += """
static bool ui_nav_bg_draw(uint8_t *fb, unsigned slot, int x, int y, int w) {
    (void)fb; (void)slot; (void)x; (void)y; (void)w; return false;
}
static app_nav_theme_t nav_theme;
static app_nav_background_t nav_background;
static app_nav_background_t app_settings_nav_background(void) { return nav_background; }
static app_nav_theme_t app_settings_nav_theme(void) { return nav_theme; }
"""
    for name in ("icon", "paint_nav_tile", "nav_art", "ui_nav_draw_background", "ui_nav_draw", "ui_nav_hit"):
        source += function(name, ROOT / "main/ui/ui_nav.c") + "\n"
    return source
