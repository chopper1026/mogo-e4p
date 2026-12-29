/* 固定文案词典；堆栈、TF、网络和用户输入不参与匹配。/ Fixed-copy dictionary; never match stack, TF, network or user input. */
#include "ui_locale.h"
#include <stdint.h>
#include <string.h>
typedef struct {
    const char *key;
    uint16_t tw, en;
} entry_t;
#include "locale_packed.inc"

// 所有返回值都直接引用只读数据，跨次查找仍有效。
// Return stable pointers into read-only storage, valid across subsequent lookups.
static const char *catalog_text(size_t index, ui_language_t lang) {
    const entry_t *entry = &catalog[index];
    size_t block = index / CATALOG_STRIDE;
    if (lang == UI_LANG_TW)
        return entry->tw == UINT16_MAX ? entry->key : (const char *)tw_pool + tw_bases[block] + entry->tw;
    return entry->en == UINT16_MAX ? entry->key : (const char *)en_pool + en_bases[block] + entry->en;
}
const char* ui_tr_for(ui_language_t lang, const char* key) {
    extern const char _rodata_start[], _rodata_end[];
    if (lang == UI_LANG_CN || !key || (uintptr_t)key < (uintptr_t)_rodata_start ||
        (uintptr_t)key >= (uintptr_t)_rodata_end)
        return key;
    size_t lo = 0, hi = sizeof(catalog) / sizeof(*catalog);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = strcmp(key, catalog[mid].key);
        if (!c) return catalog_text(mid, lang);
        if (c < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    return key;
}
const char* ui_tr(const char* literal) {
    return ui_tr_for(ui_language(), literal);
}
