/*
 * SPDX-FileCopyrightText: 2026 chopper1026
 * SPDX-FileCopyrightText: 2026 mindreset
 * SPDX-License-Identifier: GPL-3.0-only AND Apache-2.0
 * 中文：从 app_book.c 迁入的交互逻辑保留 Apache-2.0；新增模块边界适用 GPL-3.0-only。
 * English: Interaction logic moved from app_book.c retains Apache-2.0; the new module boundary is GPL-3.0-only.
 * 中文：从阅读页迁入的查词、长按选字和划线菜单交互。
 * English: Dictionary, long-press selection and highlight menus moved from the reading page.
 */
#include "reader_selection_ui.h"
#include "book/reader_dictionary.h"
#include <string.h>

void reader_selection_ui_cancel(reader_selection_ui_t *state) {
    reader_dictionary_cancel();
    reader_selection_cancel(state->selection);
    *state->dictionary = (ui_reader_dictionary_t){0};
    *state->menu = (ui_reader_highlight_menu_t){0};
    *state->highlight_id = 0;
    *state->rehighlight = false;
    state->existing_hold = false;
    *state->feedback = false;
    *state->notice_until = 0;
    state->history_count = 0;
}
static app_redraw_t dictionary_dismiss(reader_selection_ui_t *state,const reader_selection_ui_hooks_t *hooks) {
    reader_selection_ui_cancel(state);
    hooks->invalidate();
    return APP_REDRAW_PAGE;
}
static void dictionary_query(reader_selection_ui_t *state,size_t chapter,
    const reader_selection_ui_hooks_t *hooks,const char *query,book_dictionary_kind_t kind) {
    char saved[129]; hooks->copy_text(saved, sizeof(saved), query);
    memset(state->result, 0, sizeof*state->result);
    hooks->copy_text(state->result->query, sizeof(state->result->query), saved);
    state->result->kind = state->dictionary->kind = kind;
    state->dictionary->can_character = false;
    state->dictionary->next_offset = 0;
    state->dictionary->loading = reader_dictionary_start(kind, saved);
    if (!state->dictionary->loading) state->result->status = BOOK_DICTIONARY_BUSY;
    state->dictionary->open = true; state->dictionary->offset = 0;
    state->history_count = 0;
    state->chapter = chapter;
}
static EpdRect dictionary_union(EpdRect a, EpdRect b) {
    int right = a.x + a.width > b.x + b.width ? a.x + a.width : b.x + b.width;
    int bottom = a.y + a.height > b.y + b.height ? a.y + a.height : b.y + b.height;
    if (b.x < a.x) a.x = b.x;
    if (b.y < a.y) a.y = b.y;
    a.width = right - a.x; a.height = bottom - a.y; return a;
}
bool reader_selection_ui_capture(const reader_selection_ui_t *state,const book_layout_glyph_t *g,
    size_t count,int x,int y,bool *first) {
    if (state->selection->dragging || (!*state->rehighlight && state->menu->mode != UI_HL_MENU_SELECT) ||
        ui_reader_highlight_menu_hit(state->menu,x,y) != UI_HL_ACTION_NONE) return false;
    return reader_view_selection_handle(state->selection,g,count,x,y,first);
}
static void highlight_open_menu(reader_selection_ui_t *state,const reader_selection_ui_frame_t *frame,
    const reader_selection_ui_hooks_t *hooks,ui_hl_menu_mode_t mode,const book_layout_glyph_t *g,size_t count) {
    const bool has_note = *state->highlight_id && hooks->has_note(*state->highlight_id);
    EpdRect bounds = reader_view_selection_bounds(state->selection,g,count,frame->width,frame->height);
    (void)ui_reader_highlight_menu_layout(state->menu, mode, hooks->card_book(),
                                          state->selection->dict_eligible, has_note,
                                          bounds, frame->width, frame->height, 48);
}
bool reader_selection_ui_turn(reader_selection_ui_t *state,const reader_selection_ui_frame_t *frame,
    const reader_selection_ui_hooks_t *hooks) {
    if (state->chapter != frame->chapter || !frame->reading || frame->blocked ||
        (!*state->rehighlight && state->menu->mode != UI_HL_MENU_SELECT)) return false;
    size_t count = 0;
    const book_layout_glyph_t *g = book_layout_glyphs(frame->page,&count);
    if (!reader_selection_turn(state->selection,frame->text,frame->len,g,count,frame->page,book_layout_generation()))
        return false;
    if (!*state->rehighlight) highlight_open_menu(state,frame,hooks,UI_HL_MENU_SELECT,g,count);
    return true;
}
static void highlight_open_dictionary(reader_selection_ui_t *state,const reader_selection_ui_frame_t *frame,
    const reader_selection_ui_hooks_t *hooks,const book_layout_glyph_t *g,size_t count) {
    uint32_t start, end; int max_y = 0;
    if (reader_selection_range(state->selection, g, count, &start, &end))
        for (size_t i = 0; i < count; ++i)
            if (g[i].start >= start && g[i].start < end && g[i].y + g[i].height > max_y) max_y = g[i].y + g[i].height;
    state->dictionary->top = max_y >= frame->height / 2 ? 0 : frame->height - 584;
    char english[READER_SELECTION_BYTES + 1];
    book_dictionary_kind_t kind = reader_selection_english_key(state->selection->query, english)
        ? BOOK_DICTIONARY_EN_ZH : BOOK_DICTIONARY_CHINESE;
    state->character = 0;
    dictionary_query(state,frame->chapter,hooks,state->selection->query, kind);
}
app_redraw_t reader_selection_ui_gesture(reader_selection_ui_t *state,const reader_selection_ui_frame_t *frame,
    const reader_selection_ui_hooks_t *hooks,app_ctx_t *ctx,const ui_gesture_event_t *ev,bool *handled,EpdRect *area) {
    if (!frame->reading || !frame->text) return APP_REDRAW_NONE;
    bool active = state->selection->active;
    if (!active && (ev->type != UI_GESTURE_LONG_PRESS || frame->blocked)) return APP_REDRAW_NONE;
    *handled = true;
    size_t count = 0;
    const book_layout_glyph_t *g = book_layout_glyphs(frame->page, &count);
    if (active && (state->chapter != frame->chapter || frame->stale() || state->selection->generation != book_layout_generation() ||
        state->selection->page != frame->page || !g)) return dictionary_dismiss(state,hooks);
    const bool vertical = book_layout_vertical();
    if (ev->type == UI_GESTURE_CANCEL) {
        if (state->existing_hold) {
            state->existing_hold = false;
            return dictionary_dismiss(state,hooks);
        }
        if (!state->selection->dragging) return APP_REDRAW_NONE;
        EpdRect old = ui_reader_dictionary_selection_ex(ctx->fb, state->selection, g, count, vertical);
        reader_selection_ui_cancel(state); *area = old; *state->feedback = true;
        return APP_REDRAW_AREA;
    }
    if (active && (state->dictionary->open || state->menu->mode != UI_HL_MENU_NONE || *state->rehighlight) &&
        !state->selection->dragging &&
        (ev->type == UI_GESTURE_SWIPE_L || ev->type == UI_GESTURE_SWIPE_R ||
         ev->type == UI_GESTURE_SWIPE_U || ev->type == UI_GESTURE_SWIPE_D)) return dictionary_dismiss(state,hooks);
    if (active && (ev->type == UI_GESTURE_PRESS || ev->type == UI_GESTURE_LONG_PRESS)) {
        bool first = false;
        reader_selection_t *s = state->selection;
        bool handle = reader_selection_ui_capture(state,g,count,ev->x0,ev->y0,&first);
        if (!handle && ev->type == UI_GESTURE_LONG_PRESS && !s->dragging &&
            ui_reader_highlight_menu_hit(state->menu,ev->x0,ev->y0) == UI_HL_ACTION_NONE)
            handle = reader_view_selection_handle(s,g,count,ev->x0,ev->y0,&first);
        state->grab_x = state->grab_y = 0;
        if (!handle) {
            // 也可直接长按目标字，续选或回缩最近的可见端点。
            // Holding a target glyph also extends or shrinks the nearest visible endpoint.
            uint32_t at;
            if (ev->type != UI_GESTURE_LONG_PRESS || state->menu->mode != UI_HL_MENU_SELECT ||
                ui_reader_highlight_menu_hit(state->menu,ev->x0,ev->y0) != UI_HL_ACTION_NONE ||
                !reader_selection_hit_byte(g,count,ev->x0,ev->y0,&at)) return APP_REDRAW_NONE;
            bool move_start = !s->before && (s->after || at < s->start + (s->end - s->start) / 2);
            first = move_start == (s->anchor <= s->focus);
            if (s->before && s->after) {
                // 中间页没有可见端点，长按可把终点收回本页。/ On an interior page, bring the end back to the held glyph.
                if (!reader_selection_select_range(s,frame->text,frame->len,g,count,s->page,s->generation,
                                                   s->start,g[count-1].start + g[count-1].length))
                    return APP_REDRAW_NONE;
            }
        }
        if (first) { size_t at = s->anchor; s->anchor = s->focus; s->focus = at; }
        s->dragging = true;
        s->extend_word = false;
        if (handle) {
            const book_layout_glyph_t *cell = &g[s->focus];
            state->grab_x = cell->x + cell->width / 2 - ev->x0;
            state->grab_y = cell->y + cell->height / 2 - ev->y0;
        } else {
            (void)reader_selection_move(s,frame->text,frame->len,g,count,ev->x0,ev->y0);
        }
        state->feedback_ms = ctx->now_ms;
        if (*state->rehighlight) return APP_REDRAW_NONE;
        // 抓住圆点时正文未变，只刷新菜单、箭头和阴影。/ A handle grab leaves the text intact. Refresh only the menu, caret and shadow.
        EpdRect box = state->menu->box;
        *area = handle && state->menu->mode != UI_HL_MENU_NONE
            ? (EpdRect){box.x,box.y-8,box.width+2,box.height+16}
            : (EpdRect){0,0,frame->width,frame->height};
        reader_dictionary_cancel();
        *state->dictionary = (ui_reader_dictionary_t){0};
        *state->menu = (ui_reader_highlight_menu_t){0};
        hooks->render(ctx, ctx->fb);
        *state->feedback = true; return APP_REDRAW_AREA;
    }
    if (ev->type == UI_GESTURE_LONG_PRESS) {
        state->grab_x = state->grab_y = 0;
        hooks->invalidate_locked();
        if (!g) {
            *state->notice_until = ctx->now_ms + 2400;
            hooks->render(ctx, ctx->fb); *area = (EpdRect){208,150,268,68};
            *state->feedback = true; return APP_REDRAW_AREA;
        }
        *state->notice_until = 0;
        // 长按命中已划线内容时，自动框选整条划线供重划、写注释或删除。
        // Holding an existing highlight selects the whole highlight for re-highlighting, notes or deletion.
        if (hooks->card_book() && hooks->highlights_loaded()) {
            uint32_t hit_byte = 0;
            if (reader_selection_hit_byte(g, count, ev->x0, ev->y0, &hit_byte)) {
                uint32_t from,to;
                const uint32_t id = hooks->hit((uint16_t)frame->chapter,hit_byte,&from,&to);
                if (id && reader_selection_select_range(state->selection,frame->text,frame->len,g,count,
                        frame->page,book_layout_generation(),from,to)) {
                    state->chapter = frame->chapter;
                    *state->highlight_id = id;
                    state->existing_hold = true;
                    *state->rehighlight = false;
                    *state->menu = (ui_reader_highlight_menu_t){0};
                    hooks->render(ctx, ctx->fb);
                    *area = (EpdRect){0, 0, frame->width, frame->height};
                    *state->feedback = true;
                    return APP_REDRAW_AREA;
                }
            }
        }
        if (!reader_selection_begin(state->selection, frame->text, frame->len, g, count,
            frame->page, book_layout_generation(), ev->x0, ev->y0)) return APP_REDRAW_NONE;
        state->chapter = frame->chapter;
        *state->highlight_id = 0;
        *state->rehighlight = false;
        state->existing_hold = false;
        *state->menu = (ui_reader_highlight_menu_t){0};
        state->feedback_ms = ctx->now_ms;
        *area = ui_reader_dictionary_selection_ex(ctx->fb, state->selection, g, count, vertical);
        *state->feedback = true; return APP_REDRAW_AREA;
    }
    if (ev->type == UI_GESTURE_MOVE && state->selection->dragging && ctx->now_ms - state->feedback_ms >= 120) {
        reader_selection_t previous = *state->selection;
        if (!reader_selection_move(state->selection, frame->text, frame->len, g, count, ev->x + state->grab_x, ev->y + state->grab_y)) return APP_REDRAW_NONE;
        EpdRect old = ui_reader_dictionary_selection_ex(ctx->fb, &previous, g, count, vertical);
        EpdRect next = ui_reader_dictionary_selection_ex(ctx->fb, state->selection, g, count, vertical);
        *area = dictionary_union(old, next); *state->feedback = true;
        state->feedback_ms = ctx->now_ms; return APP_REDRAW_AREA;
    }
    if (ev->type == UI_GESTURE_RELEASE && state->existing_hold) {
        state->existing_hold = false;
        highlight_open_menu(state,frame,hooks,UI_HL_MENU_EXISTING, g, count);
        return APP_REDRAW_PAGE;
    }
    if (ev->type == UI_GESTURE_RELEASE && state->selection->dragging) {
        (void)reader_selection_move(state->selection, frame->text, frame->len, g, count, ev->x + state->grab_x, ev->y + state->grab_y);
        state->selection->dragging = false;
        if (*state->highlight_id && hooks->card_book() && hooks->highlights_loaded()) {
            uint32_t start = 0, end = 0, updated_id = 0;
            if (reader_selection_range(state->selection, g, count, &start, &end) &&
                hooks->change(*state->highlight_id,start,end,&updated_id)) {
                *state->highlight_id = updated_id;
                if (hooks->range(updated_id,&start,&end)) {
                    (void)reader_selection_select_range(state->selection, frame->text, frame->len, g, count,
                        frame->page, book_layout_generation(), start,end);
                }
                *state->rehighlight = false;
                highlight_open_menu(state,frame,hooks,UI_HL_MENU_EXISTING, g, count);
                return APP_REDRAW_PAGE;
            }
            hooks->notice("更新划线失败，请检查 TF 卡",ctx->now_ms + 2200);
            return dictionary_dismiss(state,hooks);
        }
        if (hooks->card_book()) {
            highlight_open_menu(state,frame,hooks,UI_HL_MENU_SELECT, g, count);
            return APP_REDRAW_PAGE;
        }
        if (state->selection->dict_eligible) {
            highlight_open_dictionary(state,frame,hooks,g, count);
            return APP_REDRAW_PAGE;
        }
        hooks->notice("选区超过查词长度上限",ctx->now_ms + 2200);
        return dictionary_dismiss(state,hooks);
    }
    if (ev->type == UI_GESTURE_TAP && state->menu->mode != UI_HL_MENU_NONE) {
        ui_hl_action_t action = ui_reader_highlight_menu_hit(state->menu, ev->x0, ev->y0);
        if (action == UI_HL_ACTION_NONE) return dictionary_dismiss(state,hooks);
        if (action == UI_HL_ACTION_HIGHLIGHT) {
            if (!hooks->card_book()) return dictionary_dismiss(state,hooks);
            if (!hooks->highlights_loaded()) hooks->highlights_load();
            uint32_t start = 0, end = 0, new_id = 0;
            if (reader_selection_range(state->selection, g, count, &start, &end) &&
                hooks->change(0,start,end,&new_id)) {
                *state->highlight_id = new_id;
                if (hooks->range(new_id,&start,&end)) {
                    (void)reader_selection_select_range(state->selection, frame->text, frame->len, g, count,
                        frame->page, book_layout_generation(), start,end);
                }
                highlight_open_menu(state,frame,hooks,UI_HL_MENU_JUST_SAVED, g, count);
                return APP_REDRAW_PAGE;
            }
            hooks->notice("保存划线失败，请检查 TF 卡",ctx->now_ms + 2200);
            return dictionary_dismiss(state,hooks);
        }
        if (action == UI_HL_ACTION_DICTIONARY) {
            if (!state->selection->dict_eligible) return APP_REDRAW_NONE;
            *state->menu = (ui_reader_highlight_menu_t){0};
            highlight_open_dictionary(state,frame,hooks,g, count);
            return APP_REDRAW_PAGE;
        }
        if (action == UI_HL_ACTION_NOTE) {
            uint32_t target_id = *state->highlight_id;
            if (target_id && hooks->note(target_id)) return APP_REDRAW_PAGE;
            return dictionary_dismiss(state,hooks);
        }
        if (action == UI_HL_ACTION_REHIGHLIGHT) {
            *state->menu = (ui_reader_highlight_menu_t){0};
            *state->rehighlight = true;
            return APP_REDRAW_PAGE;
        }
        if (action == UI_HL_ACTION_DELETE) {
            if (*state->highlight_id && hooks->remove_failed(*state->highlight_id))
                hooks->notice("删除保存失败，请检查 TF 卡",ctx->now_ms + 2200);
            return dictionary_dismiss(state,hooks);
        }
        return APP_REDRAW_NONE;
    }
    if (ev->type == UI_GESTURE_TAP && *state->rehighlight && !state->selection->dragging) {
        return dictionary_dismiss(state,hooks);
    }
    if (ev->type == UI_GESTURE_TAP && state->dictionary->open) {
        ui_dictionary_action_t action = ui_reader_dictionary_action(state->dictionary, ev->x0, ev->y0);
        if (action == UI_DICTIONARY_CLOSE) return dictionary_dismiss(state,hooks);
        if (action == UI_DICTIONARY_EN_ZH || action == UI_DICTIONARY_EN_EN) {
            book_dictionary_kind_t kind = action == UI_DICTIONARY_EN_ZH ? BOOK_DICTIONARY_EN_ZH : BOOK_DICTIONARY_EN_EN;
            if (kind == state->dictionary->kind) return APP_REDRAW_NONE;
            dictionary_query(state,frame->chapter,hooks,state->selection->query, kind);
        } else if (action == UI_DICTIONARY_PREV || action == UI_DICTIONARY_NEXT) {
            if (!reader_view_dictionary_step(state->dictionary,state->result,state->history,
                                             &state->history_count,action)) return APP_REDRAW_NONE;
        } else if (action == UI_DICTIONARY_CHARACTER) {
            char one[READER_SELECTION_BYTES + 1];
            state->character = reader_selection_character(state->selection->query, state->character, one);
            if (!one[0]) return APP_REDRAW_NONE;
            dictionary_query(state,frame->chapter,hooks,one, BOOK_DICTIONARY_CHINESE);
        } else return APP_REDRAW_NONE;
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
app_redraw_t reader_selection_ui_tick(reader_selection_ui_t *state,const reader_selection_ui_frame_t *frame,
    const reader_selection_ui_hooks_t *hooks,app_ctx_t *ctx) {
    // 调整端点时只做跟手输出；取消并抬手后再归一，不把整页刷新塞进拖动中。
    // Endpoint drags use live output; normalize a cancelled drag after release, outside the active contact.
    if (frame->reading && frame->presented && !state->dictionary->open &&
        state->menu->mode == UI_HL_MENU_NONE && !state->selection->dragging &&
        !state->existing_hold && !*state->rehighlight &&
        (!ctx->touch || !ctx->touch->touched))
        return APP_REDRAW_PAGE;
    if (*state->notice_until && ctx->now_ms >= *state->notice_until &&
        (!ctx->touch || !ctx->touch->touched)) {
        *state->notice_until = 0;
        return APP_REDRAW_PAGE;
    }
    if (!state->selection->active) return APP_REDRAW_NONE;
    if (!frame->reading || !frame->text || state->chapter != frame->chapter ||
        state->selection->generation != book_layout_generation() ||
        state->selection->page != frame->page || frame->stale()) return dictionary_dismiss(state,hooks);
    if (state->dictionary->loading && (!ctx->touch || !ctx->touch->touched) &&
        reader_dictionary_poll(state->result)) {
        reader_view_dictionary_ready(state->dictionary,state->result,state->history_count);
        return APP_REDRAW_PAGE;
    }
    return APP_REDRAW_NONE;
}
