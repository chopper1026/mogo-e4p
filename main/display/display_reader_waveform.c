/* SPDX-License-Identifier: Apache-2.0
 * 中文：阅读页翻页的柔和灰边与黑白端点强度，保留抗锯齿目标、相数和周期清残影。
 * English: Soften gray edges and set black/white endpoint strength on reader turns,
 * preserving antialiased targets, phase count and periodic cleanup.
 * 冻结：白底到中灰最多提前两相回浅；to=0 只把裁表砍掉的 5 次推黑补回原厂 18 次，
 * 占用本行前导保持相，相数、帧时序与其他迁移不改。
 * 黑弱白强是实屏问题：旧字擦白 18~24 次而新字推黑曾被裁到 13 次。
 * Frozen: advance at most two settling phases for white-to-midgray; for to=0 restore only
 * the five trim-cut pushes to the vendor's 18 by consuming that row's leading holds, keeping
 * phase count, frame timing and every other transition unchanged. The imbalance is a panel
 * issue: 18-24 erases against 13 black pushes for the new glyphs.
 * 冻结修订（2026-12-05）：应用户要求在标准固件提供夜间模式，普通夜间文字翻页仍用 46 相 27 号。
 * 夜间手刷保留单轮清白，用 27 号的白底转换重画，白到白保持；日间波形不变。
 * Frozen revision (2026-12-05): provide Night mode in standard firmware at the user’s request; retain the 46-phase recipe 27 for ordinary night text turns.
 * Keep one white clear for manual night refresh and redraw using recipe 27 with white-to-white held; leave daytime waveforms unchanged.
 * 用户 2026-10-19 反馈阅读页数秒后回灰：纯白目标改用水波纹已验证的完整擦白列，
 * 其余灰阶、文字软化与帧时序不变。
 * User report 2026-10-19: reader pages drift gray within seconds; pure-white targets now
 * reuse the verified main-page water whitening column, leaving other grays and timing intact.
 * 用户 2026-10-21 修订：水波纹改回原厂 GL16 表，保留每种灰阶转换的前导擦除；
 * 专用白列表删除，本文件只保留文字软化与整页白列两张阅读表。
 * User revision 2026-10-21: water turns return to the vendor GL16 table with each
 * transition's leading erase; the dedicated white column is gone, leaving only the
 * text-softening and full-page white-column reader tables.
 * 用户 2026-10-22 反馈翻页后正文仍不够黑：裁表只砍黑饱和段，白段一相未砍。三张阅读表
 * 统一把 to=0 补回原厂 18 次连续推黑，改用本行前导保持相，表长与翻页时间不变；
 * 水波纹另用一条同源表，保留原厂前导擦除和白列。
 * User report 2026-10-22: text stays too light after a turn because the trim cut only the
 * black saturation run. All three reader tables now restore the vendor's 18 consecutive
 * black pushes for to=0 by reusing that row's leading holds, leaving table length and turn
 * time unchanged; water keeps its own table with the vendor leading erase and white column.
 * 用户 2026-10-25 续定：背景页用一张更深裁的派生表（擦除/白黑饱和再收，to=0 增黑保留），
 * 两个 accessor 在设置了阅读背景时自动切换；参数按残影与文字黑度上机回调。
 * User follow-up of 2026-10-25: background pages use a deeper-trimmed derivative (erase and
 * both saturation runs trimmed again, to=0 boost kept); the two accessors switch to it
 * automatically while a reading background is set; tune the numbers on hardware against
 * ghosting and text blackness.
 * 用户 2026-10-26：二次裁剪让背景页旧字转白擦不净，改借主页水波纹单向白列；
 * 2026-11-17 为减白闪转用无背景白列，黑→白从 24 拍减到 18 拍。
 * User reports: the second trim left glyph ghosts, so background turns took the main
 * page's one-way white column on 2026-10-26. On 2026-11-17 they switched to the plain
 * reader white column to reduce flash, dropping black-to-white from 24 to 18 pushes.
 * 用户 2026-11-19 反馈残影：背景表黑→白改为连续 21 拍，灰→白恢复 11-17 改动前的
 * 单向序列；相数、末尾保持、无背景水波纹和独立插图表不改。
 * User report 2026-11-19: residual images. Background turns use 21 consecutive white
 * pushes from black and restore the pre-November 17 one-way sequence from gray. Phase
 * count, trailing holds, plain reader water, and the illustration table stay unchanged.
 * 用户 2026-10-27：水波纹落到插图页时，剥掉深色对前导擦白的代价显形——旧字转图片灰留下
 * 字形残影；改用整页表后旧字清了，但整页表保留原厂相等对，脏区膨胀带上的未变化像素被
 * 黑白往返推出一圈细线。插图页现在用独立派生表：深色对保留擦白，相等对保持。
 * User report 2026-10-27: on water-turn illustration pages the stripped dark-pair erase showed
 * up as the previous page's glyph ghosts where text gave way to image gray. The page table fixed
 * that but keeps the vendor equal pairs, so dilation's unchanged pixels took a white-black trip
 * and drew a thin outline. Illustration pages now have their own derivative: dark pairs keep
 * the erase, equal pairs hold.
 * 冻结修订（2026-12-04）：日间表不变；夜间普通翻页只用 27 号。
 * 相等灰度补驱限黑白端点，不增加相数，不保留对照波形入口。
 * Frozen revision (2026-12-04): leave daytime tables intact and use only recipe 27 for ordinary night turns.
 * Same-state top-up is limited to black and white endpoints without adding phases.
 * There is no runtime entry for comparison waveforms.
 * 冻结修订（2026-12-06）：用户反馈开启阅读背景后文字变灰变淡，实测 29 相零增时补强后改用方案 2：
 * 取消背景派生表的二次黑饱和裁剪（BG_TRIM_SAT_CUT=0），相数由 29 相调整为 33 相，全部 to=1..14
 *（无论白底还是灰底起点）完整保留与无背景表及 37 相归一表一致的 13 拍（to=4 为 12 拍）黑饱和段；
 * 同时针对文字压在方格/点阵或旧字重合处出现灰点的问题，给背景表与无背景普通文字翻页表的未变纯黑
 * (0,0) 均在 15→0 末尾补 4 拍单向推黑（不擦白、不增相数、无黑闪），其余非白等灰 (1..14,1..14) 仍全保持；
 * 末尾 3 相保持、to=0 补黑 18 拍、白列（黑→白 21 拍与主页单向灰→白）及深色对剥擦白不变；
 * 独立插图表保留 BG_IMAGE_SAT_CUT=4（33 相），无背景水波纹与夜间表均不变。
 * Frozen revision (2026-12-06): after user testing of the 29-phase zero-cost boost for pale
 * background text, switch to option 2: stop second-pass black-saturation trimming on the
 * background derivative (BG_TRIM_SAT_CUT=0), moving it from 29 to 33 phases so every to=1..14
 * pair (from both white and gray backgrounds) retains the full 13-push (12 for to=4) black
 * saturation run matching the plain reader and 37-phase normalize tables. To eliminate gray
 * dots where glyphs land on isolated 1px grid/dot points or prior text, also reinforce
 * unchanged black (0,0) with 4 trailing darken pushes aligned to 15->0 on both the background
 * table and the plain text-turn table (no erase, no extra phases, no flashing) while keeping
 * non-black equal pairs (1..14) held. Trailing three holds, 18-push to=0, white column
 * (21-push black-to-white plus main-water one-way gray-to-white), dark-pair erase stripping,
 * the illustration table (BG_IMAGE_SAT_CUT=4, 33 phases), plain water and night tables stay unchanged.
 *
 * 用户 2026-12-05：水波纹停下后正文还会再暗一下——原厂每个动作段前垫着 16 相前导保持，
 * 擦除波前扫过时新字的推黑才刚开始（带内约 177ms）。改为修订 2026-10-21 的「保留前导擦除」：
 * 无背景的水波纹改用快表，动作段左对齐到第 0 相、相等对保持，相数与帧时序不变、翻页时长不变；
 * 背景与插图派生表仍从原表派生，迁移顺序维持原厂。
 * User report 2026-12-05: text darkened once more after the ripple stopped -- every vendor run
 * sits behind 16 leading holds, so new glyphs only begin to darken once the erase front has
 * swept past (about 177 ms inside a band). This revises the 2026-10-21 "keep the leading
 * erase": no-background water turns take a fast table with runs left-aligned to phase 0 and
 * equal pairs held, keeping the phase count, frame timing and turn length; the background and
 * illustration derivatives still derive from the original table in vendor order.
 */
#include "display_reader_waveform.h"
#include "display_main_waveform.h"
#include "e0470_epaper_waveform.h"
#include "e0470_waveform_trim.h"
#include "settings.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include <stdbool.h>
#include <string.h>

// 背景页二次裁剪参数：在 37 相水波纹表上仅收擦除与白饱和余量、不二次裁黑饱和（33 相）。
// Second-pass trim for background pages: shave erase and white-saturation slack off the 37-phase
// water table while keeping black saturation uncut (33 phases).
#define BG_TRIM_ERASE_MAX 7
#define BG_TRIM_SAT_CUT 0
#define BG_TRIM_WHITE_SAT_CUT 3
#define BG_TRIM_HOLD 3
#define BG_BLACK_TO_WHITE_PUSHES 21
// 阅读翻页未变纯黑 (0,0) 末尾单向补黑拍数：对齐 15→0 末段，与栏位静态黑补偿一致。
// Trailing darken pushes for unchanged black (0,0) on reader turns: aligned with 15->0 and chrome reinforcement.
#define READER_BLACK_TOPUP_PUSHES 4
// 插图页不裁擦除：原厂最长 19 相全留，旧字转图片灰才不会半路停住留下字形；黑饱和裁切维持 4 拍（33 相）。
// Illustration pages keep the vendor erase uncut (19 phases max), so an old glyph turning
// into an image gray cannot stall halfway and leave its shape behind; black sat cut stays at 4 (33 phases).
#define BG_IMAGE_ERASE_MAX 19
#define BG_IMAGE_SAT_CUT 4

static uint8_t s_data[E0470_GL16_FRAMES][16][4];
static const EpdWaveformPhases s_phases = {E0470_GL16_FRAMES, (const uint8_t*)s_data, NULL};
static const EpdWaveformPhases* s_ranges[] = {&s_phases};
static const EpdWaveformMode s_mode = {5, 1, s_ranges};
static const EpdWaveformMode* s_modes[] = {&s_mode};
static EpdWaveform s_waveform = {.num_modes=1, .num_temp_ranges=1, .mode_data=s_modes};
static bool s_ready;

static uint8_t s_page_data[E0470_GL16_FRAMES][16][4];
static const EpdWaveformPhases s_page_phases = {E0470_GL16_FRAMES, (const uint8_t*)s_page_data, NULL};
static const EpdWaveformPhases* s_page_ranges[] = {&s_page_phases};
static const EpdWaveformMode s_page_mode = {5, 1, s_page_ranges};
static const EpdWaveformMode* s_page_modes[] = {&s_page_mode};
static EpdWaveform s_page_waveform = {.num_modes=1, .num_temp_ranges=1, .mode_data=s_page_modes};
static bool s_page_ready;

static uint8_t s_water_data[E0470_GL16_FRAMES][16][4];
static const EpdWaveformPhases s_water_phases = {E0470_GL16_FRAMES, (const uint8_t*)s_water_data, NULL};
static const EpdWaveformPhases* s_water_ranges[] = {&s_water_phases};
static const EpdWaveformMode s_water_mode = {5, 1, s_water_ranges};
static const EpdWaveformMode* s_water_modes[] = {&s_water_mode};
static EpdWaveform s_water_waveform = {.num_modes=1, .num_temp_ranges=1, .mode_data=s_water_modes};
static bool s_water_ready;

// 水波纹快表：基表（water_table）左对齐后把相等对置保持，只服务无背景的水波纹翻页。
// 相数与基表相同，错相 8 带的拍数、节拍和翻页时长都不变。
// Water fast table: the base table left-aligned with equal pairs held, for no-background water
// turns only. The phase count matches the base, so the staggered eight-band tick count, its
// cadence and the turn length all stay put.
static uint8_t s_water_fast_data[E0470_GL16_FRAMES][16][4];
static const EpdWaveformPhases s_water_fast_phases = {E0470_GL16_FRAMES, (const uint8_t*)s_water_fast_data, NULL};
static const EpdWaveformPhases* s_water_fast_ranges[] = {&s_water_fast_phases};
static const EpdWaveformMode s_water_fast_mode = {5, 1, s_water_fast_ranges};
static const EpdWaveformMode* s_water_fast_modes[] = {&s_water_fast_mode};
static EpdWaveform s_water_fast_waveform = {.num_modes=1, .num_temp_ranges=1, .mode_data=s_water_fast_modes};
static bool s_water_fast_ready;

// 背景页派生表：相数运行时定，结构与上面三张同构。
// Background derivative: the phase count lands at runtime; the structure mirrors the three above.
static uint8_t s_bg_data[E0470_GL16_FRAMES][16][4];
static EpdWaveformPhases s_bg_phases;
static const EpdWaveformPhases* s_bg_ranges[1];
static const EpdWaveformMode s_bg_mode = {5, 1, s_bg_ranges};
static const EpdWaveformMode* s_bg_modes[] = {&s_bg_mode};
static EpdWaveform s_bg_waveform = {.num_modes=1, .num_temp_ranges=1, .mode_data=s_bg_modes};
static bool s_bg_ready;

// 插图页派生表：与背景表同源，但深色对保留前导擦白；相数同样运行时定。
// Illustration derivative: same base as the background table, but dark pairs keep their
// leading erase; the phase count also lands at runtime.
static uint8_t s_image_data[E0470_GL16_FRAMES][16][4];
static EpdWaveformPhases s_image_phases;
static const EpdWaveformPhases* s_image_ranges[1];
static const EpdWaveformMode s_image_mode = {5, 1, s_image_ranges};
static const EpdWaveformMode* s_image_modes[] = {&s_image_mode};
static EpdWaveform s_image_waveform = {.num_modes=1, .num_temp_ranges=1, .mode_data=s_image_modes};
static bool s_image_ready;

// E4P 原厂 GL16 的白饱和不足：大片旧文字转白后会在数秒内回灰。主页水波纹已验证
// 把全部剩余相用作同向擦白可以消除；这里只替换 to=15 一列，其余迁移和帧时序不动。
// The E4P vendor GL16 under-saturates white: large text-to-white areas drift gray
// within seconds. The main-page water table already uses every remaining phase as a
// white push; copy only its to=15 column, leaving all other pairs and timing alone.
static void copy_white_column(uint8_t (*dst)[16][4]) {
    const EpdWaveformPhases* water = e0470_waveform_phases(display_main_water_waveform(), MODE_GL16);
    if (!water || !water->luts || water->phases != E0470_GL16_FRAMES || water->phase_times) return;
    for (int f = 0; f < E0470_GL16_FRAMES; ++f)
        memcpy(dst[f][15], water->luts + ((size_t)f * 16 + 15) * 4, 4);
}

// 表字节布局与裁表工具一致：data[frame][to][from/4]，每字节高位起 4 个 2bit 动作。
// Same byte layout as the trim tool: data[frame][to][from/4], four 2-bit actions MSB-first.
static int bg_get(const uint8_t (*data)[16][4], int f, int to, int from) {
    return (data[f][to][from / 4] >> (6 - 2 * (from % 4))) & 3;
}
static void bg_set(uint8_t (*data)[16][4], int f, int to, int from, int v) {
    const int shift = 6 - 2 * (from % 4);
    data[f][to][from / 4] =
        (uint8_t)((data[f][to][from / 4] & ~(3u << shift)) | ((unsigned)v << shift));
}

// 未变纯黑 (0,0) 借用 15→0 末尾 4 拍单向补黑，压实文字重叠与方格/点阵重合灰点，不擦白、无黑闪。
// Reinforce unchanged black (0,0) on the last four 15->0 pushes (no erase, no flash)
// so glyphs overlapping prior text or grid/dots stay solid black.
static void add_black_topup(uint8_t (*data)[16][4], int frames) {
    int topup = 0;
    for (int f = frames - 1; f >= 0 && topup < READER_BLACK_TOPUP_PUSHES; --f) {
        if (bg_get(data, f, 0, 15) == 1) {
            bg_set(data, f, 0, 0, 1);
            ++topup;
        }
    }
}

static void set_action(int phase, int to, int action) {
    // from=15 占该字节最低两位；其余三对不变。/ from=15 occupies only the lowest two bits.
    s_data[phase][to][3] = (uint8_t)((s_data[phase][to][3] & ~3u) | (unsigned)action);
}

const EpdWaveform* display_reader_text_waveform(void) {
    if (s_ready) return &s_waveform;
    const EpdWaveformPhases* original = e0470_waveform_phases(&E0470_TEXTTURN_WAVEFORM, MODE_GL16);
    if (!original || !original->luts || original->phases != E0470_GL16_FRAMES || original->phase_times)
        return &E0470_TEXTTURN_WAVEFORM;
    memcpy(s_data, original->luts, sizeof(s_data));
    for (int to = 1; to < 15; ++to) {
        int first_white = original->phases, last_black = -1;
        for (int f = 0; f < original->phases; ++f) {
            int action = e0470_phase_action(original, f, to, 15);
            if (action == 2 && first_white == original->phases) first_white = f;
            if (action == 1) last_black = f;
        }
        int prefix_black = 0, tail_white = 0;
        for (int f = 0; f < first_white; ++f)
            prefix_black += e0470_phase_action(original, f, to, 15) == 1;
        for (int f = last_black + 1; f < original->phases; ++f)
            tail_white += e0470_phase_action(original, f, to, 15) == 2;
        int moves = tail_white >= 4 && prefix_black >= 6 ? 2 :
                    tail_white >= 2 && prefix_black >= 4 ? 1 : 0;
        if (!moves) continue;
        // 交换动作而非删相；保留起点、末尾回浅及所有保持相，不增加第二次推屏。
        // Swap pulses instead of dropping phases; retain the start, final settling and holds.
        int rank = 0, moved = 0, white = last_black + 1;
        int target_rank = prefix_black - (moves == 2 ? 5 : 3);
        for (int f = 0; f < first_white && moved < moves; ++f) {
            if (e0470_phase_action(original, f, to, 15) != 1) continue;
            if (rank++ != target_rank) continue;
            while (white < original->phases && e0470_phase_action(original, white, to, 15) != 2) ++white;
            if (white == original->phases) break;
            set_action(f, to, 2); set_action(white++, to, 1);
            ++moved; target_rank += 2;
        }
    }
    copy_white_column(s_data);
    e0470_boost_black_column(s_data, E0470_GL16_FRAMES);
    add_black_topup(s_data, E0470_GL16_FRAMES);
    s_waveform.temp_intervals = E0470_TEXTTURN_WAVEFORM.temp_intervals;
    s_ready = true;
    return &s_waveform;
}

const EpdWaveform* display_reader_ink_waveform(void) {
    // 与背景设置无关的全页表：归一表拿它做基底，整屏 pass 的字芯墨度不能随背景开关漂移。
    // Background-independent page table: the normalize table builds on it so the whole-screen
    // pass lands on the same glyph ink whether or not a reading background is set.
    if (s_page_ready) return &s_page_waveform;
    const EpdWaveformPhases* base = e0470_waveform_phases(&E0470_WAVEFORM, MODE_GL16);
    if (!base || !base->luts || base->phases != E0470_GL16_FRAMES || base->phase_times)
        return &E0470_WAVEFORM;
    memcpy(s_page_data, base->luts, sizeof(s_page_data));
    copy_white_column(s_page_data);
    e0470_boost_black_column(s_page_data, E0470_GL16_FRAMES);
    s_page_waveform.temp_intervals = E0470_WAVEFORM.temp_intervals;
    s_page_ready = true;
    return &s_page_waveform;
}

const EpdWaveform* display_reader_page_waveform(void) {
    // 背景页统一走派生表：深色图形上的饱和往返更短，黑闪与扫描时长一起下降。
    // Background pages always take the derivative: shorter saturation runs over dark
    // graphics cut both the black flashing and the scan time.
    if (app_settings_book_background_path()[0]) return display_reader_bg_waveform();
    return display_reader_ink_waveform();
}

// 无背景的水波纹原表：构建逻辑保持不变，供 accessor 与背景派生表作基底。
// The no-background water table: the build stays as-is, serving the accessor and as the
// base of the background derivative.
static const EpdWaveform* water_table(void) {
    if (s_water_ready) return &s_water_waveform;
    const EpdWaveformPhases* base = e0470_waveform_phases(&E0470_WAVEFORM, MODE_GL16);
    if (!base || !base->luts || base->phases != E0470_GL16_FRAMES || base->phase_times)
        return &E0470_WAVEFORM;
    // 水波纹保留原厂前导擦除和白列，只在同一张表上补 to=0 的推黑。
    // Water keeps the vendor leading erase and white column; only to=0 gets the extra pushes.
    memcpy(s_water_data, base->luts, sizeof(s_water_data));
    e0470_boost_black_column(s_water_data, E0470_GL16_FRAMES);
    s_water_waveform.temp_intervals = E0470_WAVEFORM.temp_intervals;
    s_water_ready = true;
    return &s_water_waveform;
}

// 深色对上限：from 与 to 都不超过该值视为「深底上的文字迁移」，剥离前导擦白。
// Dark-pair ceiling: a pair with both from and to at or below it counts as text moving
// over dark art and gets its leading white erase stripped.
#define BG_DARK_MAX 7

// 相等对（同一灰阶进出一致）在差分里没有动作：原厂表却给了完整擦白+推黑，脏区膨胀带上的
// 未变化像素就跟着走一圈白黑往返。这里把前 limit 个灰阶的对角全部置保持。
// Equal pairs carry no action in a differential, yet the vendor table gives them a full
// white-then-black run, so unchanged pixels dragged along by dirty-mask dilation make a
// white-black trip. Hold the diagonal of the first `limit` grays.
static void hold_equal_pairs(uint8_t (*data)[16][4], int frames, int limit) {
    for (int g = 0; g < limit && g < 16; ++g)
        for (int f = 0; f < frames; ++f) bg_set(data, f, g, g, 0);
}

// 原厂对深色对的骨架是「先冲白轨擦除、再压黑轨饱和、灰尾落位」——深底图片上的
// 文字足迹每次翻页都整段白→黑往返，这就是黑闪。对角迁移（白→黑）没有擦除、直接
// 单调推：把深色对的前导擦白整段剥掉，只留「黑饱和 + 灰尾」右对齐，迁移变成与
// 文字落黑同向的变暗脉冲，不再有对比频闪；灰阶终点仍由原厂灰尾保证。
// The vendor skeleton for dark pairs is "erase to the white rail, saturate to the black
// rail, settle on the gray tail" -- every text footprint over dark art makes that full
// white-to-black round trip each turn, which is the black flashing. Diagonal moves
// (white-to-black) carry no erase and push monotonically: strip the leading white erase
// from dark pairs and keep only [black saturation + gray tail] right-aligned, turning the
// move into a darkening pulse in the same direction the text lands, with no contrast
// strobe; the vendor gray tail still ends on the exact target.
static void bg_strip_dark_erase(uint8_t (*data)[16][4], int frames) {
    uint8_t kept[E0470_GL16_FRAMES];
    for (int to = 0; to <= BG_DARK_MAX; ++to) {
        for (int from = 0; from <= BG_DARK_MAX; ++from) {
            if (from == to) continue;
            int a = 0;
            while (a < frames && !bg_get(data, a, to, from)) ++a;
            if (a >= frames || bg_get(data, a, to, from) != 2) continue;  // 无前导擦白则不动。/ Skip without a leading white run.
            int z = frames;
            while (z > a && !bg_get(data, z - 1, to, from)) --z;
            int e = a;
            while (e < z && bg_get(data, e, to, from) == 2) ++e;
            int len = z - e, start = frames - BG_TRIM_HOLD - len;
            if (start < a) {  // 剥离后仍超窗则再截头，保住结尾保持相。/ Still too long: cut more head, keep the trailing holds.
                start = a;
                len = frames - BG_TRIM_HOLD - start;
                e = z - len;
                if (len <= 0) continue;
            }
            for (int i = 0; i < len; ++i) kept[i] = (uint8_t)bg_get(data, e + i, to, from);
            for (int f = 0; f < frames; ++f) bg_set(data, f, to, from, 0);
            for (int i = 0; i < len; ++i) bg_set(data, start + i, to, from, kept[i]);
        }
    }
}

// 把来源的白列右对齐到保持段之前，尽量保留中间保持相。
// Right-align the source white column before the trailing holds, preserving internal holds when possible.
static void bg_copy_white_column(uint8_t (*data)[16][4], int frames,
                                 const EpdWaveform* source, int first_from) {
    const EpdWaveformPhases* water = e0470_waveform_phases(source, MODE_GL16);
    if (!water || !water->luts || water->phases != E0470_GL16_FRAMES || water->phase_times) return;
    const int limit = frames - BG_TRIM_HOLD;
    if (limit <= 0) return;
    for (int from = first_from; from < 15; ++from) {
        int first = -1, last = -1;
        for (int f = 0; f < water->phases; ++f) {
            if (!e0470_phase_action(water, f, 15, from)) continue;
            if (first < 0) first = f;
            last = f;
        }
        if (first < 0) continue;
        for (int f = 0; f < frames; ++f) bg_set(data, f, 15, from, 0);
        const int span = last - first + 1;
        if (span <= limit) {
            const int start = limit - span;
            for (int i = 0; i < span; ++i)
                bg_set(data, start + i, 15, from, e0470_phase_action(water, first + i, 15, from));
            continue;
        }
        // 只留非零动作并右对齐；仍放不下就丢掉最早的白推，保留最靠近落位的部分。
        // Keep only the non-zero actions, right-aligned; if still too long, drop the earliest
        // pushes and keep the ones closest to the settle.
        uint8_t seq[E0470_GL16_FRAMES];
        int n = 0;
        for (int f = first; f <= last; ++f) {
            const int action = e0470_phase_action(water, f, 15, from);
            if (action) seq[n++] = (uint8_t)action;
        }
        const int skip = n > limit ? n - limit : 0;
        const int start = limit - (n - skip);
        for (int i = skip; i < n; ++i) bg_set(data, start + i - skip, 15, from, seq[i]);
    }
}

// 两张派生表共用二次裁剪、黑列补强与等灰保持；其白列由调用方分别设置。
// The derivatives share trimming, black-column boost and equal-gray holds; callers set their white columns.
static int build_bg_derivative(uint8_t (*data)[16][4], int erase_max, int sat_cut, bool strip_dark_erase) {
    const EpdWaveformPhases* base = e0470_waveform_phases(water_table(), MODE_GL16);
    if (!base || !base->luts || base->phases != E0470_GL16_FRAMES || base->phase_times) return 0;
    const e0470_trim_t trim = {erase_max, sat_cut, BG_TRIM_WHITE_SAT_CUT, BG_TRIM_HOLD};
    const int frames = e0470_waveform_trim(base, &trim, data);
    if (!frames) return 0;
    e0470_boost_black_column(data, frames);
    if (strip_dark_erase) bg_strip_dark_erase(data, frames);
    // 黑闪主体在相等对：原厂表里除纯白外的 (g,g) 都带完整擦白+推黑，差分又只驱动脏行脏列，
    // 被脏区膨胀带上的未变化像素也会走一遍白黑往返。这里一律置保持。
    // The bulk of the flashing lives on equal pairs: every vendor (g,g) except pure white
    // carries a full white-then-black run, and a differential still drives the unchanged
    // pixels that dirty-mask dilation brings along. Hold them all.
    for (int g = 0; g < 15; ++g)
        for (int f = 0; f < frames; ++f) bg_set(data, f, g, g, 0);
    return frames;
}

const EpdWaveform* display_reader_bg_waveform(void) {
    if (s_bg_ready) return &s_bg_waveform;
    // 纯文字页：深色对剥掉前导擦白、不二次裁黑饱和（33 相），保住全部字边黑度与较短黑闪。
    // Text pages: strip dark-pair leading erase without cutting black saturation again (33 phases)
    // to preserve full glyph-edge darkness while keeping flash short over dark art.
    const int frames = build_bg_derivative(s_bg_data, BG_TRIM_ERASE_MAX, BG_TRIM_SAT_CUT, true);
    if (!frames) return water_table();
    add_black_topup(s_bg_data, frames);
    // 从灰恢复原来的主页白列；黑→白单独延长推白段，末尾仍保持 3 相。
    // Restore the old main-water sequence from gray; extend only black-to-white, leaving three trailing holds.
    bg_copy_white_column(s_bg_data, frames, display_main_water_waveform(), 1);
    const int end = frames - BG_TRIM_HOLD;
    const int start = end > BG_BLACK_TO_WHITE_PUSHES ? end - BG_BLACK_TO_WHITE_PUSHES : 0;
    for (int f = 0; f < frames; ++f)
        bg_set(s_bg_data, f, 15, 0, f >= start && f < end ? 2 : 0);
    s_bg_phases = (EpdWaveformPhases){.phases = frames, .luts = (const uint8_t*)s_bg_data, .phase_times = NULL};
    s_bg_ranges[0] = &s_bg_phases;
    s_bg_waveform.temp_intervals = E0470_WAVEFORM.temp_intervals;
    s_bg_ready = true;
    ESP_LOGI("reader_wf", "background table frames=%d", frames);
    return &s_bg_waveform;
}

const EpdWaveform* display_reader_image_waveform(void) {
    if (s_image_ready) return &s_image_waveform;
    // 插图页：深色对保留原厂前导擦白，旧字（from=0）落到图片灰也从白轨落位，字形不留；
    // 相等对仍保持，脏区膨胀带上的未变化像素不再被黑白往返推出一圈细线。
    // Illustration pages: dark pairs keep the vendor leading erase, so old glyphs (from=0)
    // settle on an image gray from the white rail and leave no shape; equal pairs still hold,
    // so the pixels dilation drags along no longer take a white-black trip that draws a thin
    // outline.
    const int frames = build_bg_derivative(s_image_data, BG_IMAGE_ERASE_MAX, BG_IMAGE_SAT_CUT, false);
    if (!frames) return water_table();
    bg_copy_white_column(s_image_data, frames, water_table(), 0);
    s_image_phases = (EpdWaveformPhases){.phases = frames, .luts = (const uint8_t*)s_image_data, .phase_times = NULL};
    s_image_ranges[0] = &s_image_phases;
    s_image_waveform.temp_intervals = E0470_WAVEFORM.temp_intervals;
    s_image_ready = true;
    ESP_LOGI("reader_wf", "image table frames=%d", frames);
    return &s_image_waveform;
}

const EpdWaveform* display_reader_comic_waveform(void) {
    static EpdWaveformPhases phases;
    static const EpdWaveformPhases* ranges[] = {&phases};
    static const EpdWaveformMode mode = {MODE_GC16, 1, ranges};
    static const EpdWaveformMode* modes[] = {&mode};
    static EpdWaveform wave = {.num_modes = 1, .num_temp_ranges = 1, .mode_data = modes};
    if (phases.luts) return &wave;

    const EpdWaveform* full = &E0470_FULL_WAVEFORM;
    const EpdWaveformPhases* base = e0470_waveform_phases(full, MODE_GC16);
    if (!base || !base->luts || base->phases != E0470_FULL_GC16_FRAMES) return full;
    for (int f = 0; f < base->phases; ++f) {
        if (e0470_phase_action(base, f, DISPLAY_COMIC_HOLD >> 4, DISPLAY_COMIC_HOLD & 15) !=
            e0470_phase_action(base, f, DISPLAY_COMIC_EQUIVALENT >> 4, DISPLAY_COMIC_EQUIVALENT & 15)) return full;
    }
    uint8_t (*data)[16][4] = heap_caps_malloc(base->phases * sizeof(*data), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!data) return full;
    memcpy(data, base->luts, base->phases * sizeof(*data));
    for (int frame = 0; frame < base->phases; ++frame)
        bg_set(data, frame, DISPLAY_COMIC_HOLD >> 4, DISPLAY_COMIC_HOLD & 15, 0);
    wave.temp_intervals = full->temp_intervals;
    phases = (EpdWaveformPhases){base->phases, (const uint8_t*)data, base->phase_times};
    return &wave;
}

// 水波纹快表：基表（water_table）左对齐后把相等对置保持。原厂每个动作段前垫着 16 相前导保持，
// 擦除波前扫完时新字的推黑才开始，这就是动画停下后又暗一下的来源；左对齐把动作起点搬到
// 带首，相数与帧时序不变。背景/插图派生表仍以 water_table() 为基底，顺序维持原厂。
// The water fast table: the base left-aligned, then equal pairs held. Vendor runs sit behind 16
// leading holds, so new glyphs only start to darken once the erase front has swept past --
// that is the second darkening after the animation stops; left alignment moves each run to the
// start of its band without touching the phase count or frame timing. The background and
// illustration derivatives still build on water_table() in vendor order.
static const EpdWaveform* water_fast_table(void) {
    if (s_water_fast_ready) return &s_water_fast_waveform;
    const EpdWaveformPhases* base = e0470_waveform_phases(water_table(), MODE_GL16);
    if (!base || !base->luts || base->phases != E0470_GL16_FRAMES || base->phase_times)
        return water_table();
    e0470_waveform_left_align((const uint8_t(*)[16][4])base->luts, base->phases, s_water_fast_data);
    hold_equal_pairs(s_water_fast_data, E0470_GL16_FRAMES, 16);
    s_water_fast_waveform.temp_intervals = E0470_WAVEFORM.temp_intervals;
    s_water_fast_ready = true;
    return &s_water_fast_waveform;
}

const EpdWaveform* display_reader_water_waveform(void) {
    return app_settings_book_background_path()[0] ? display_reader_bg_waveform() : water_fast_table();
}

const EpdWaveform* display_reader_water_base_waveform(void) {
    return water_table();
}

#if MOGO_READER_NIGHT_27
/* ---- 夜间纯文字翻页 / Night text turns ---- */
enum {
    NIGHT_RECIPE = 27, NIGHT_TOPUP_FIRST = 43, NIGHT_PHASES = 46,
};
static uint8_t s_night_lut[E0470_FULL_GL16_FRAMES][16][4];
static const EpdWaveformPhases s_night_phases = {
    .phases = NIGHT_PHASES, .luts = &s_night_lut[0][0][0], .phase_times = NULL,
};
static const EpdWaveformPhases *s_night_ranges[] = {&s_night_phases};
static const EpdWaveformMode s_night_mode = {MODE_GL16, 1, s_night_ranges};
static const EpdWaveformMode *s_night_modes[] = {&s_night_mode};
static EpdWaveform s_night_wave;

static bool night_build(const EpdWaveformPhases *base) {
    for (int f = 0; f < base->phases; ++f) for (int to = 0; to < 16; ++to) for (int from = 0; from < 16; ++from) {
        int action = e0470_phase_action(base, f, to, from);
        if (action < 0 || action > 2) return false;
        if (from == to) action = f >= NIGHT_TOPUP_FIRST && f < NIGHT_PHASES
            ? (to == 0 ? 1 : to == 15 ? 2 : 0) : 0;
        if (f >= NIGHT_PHASES && action) return false;
        bg_set(s_night_lut, f, to, from, action);
    }
    // 兼容实测指纹：流式加入原对照表（等灰保持），不保存或选择该表。
    // Preserve the measured fingerprint by hashing the old equal-hold reference without storing or selecting it.
    uint32_t digest = UINT32_C(2166136261);
    const uint8_t *lut = &s_night_lut[0][0][0];
    for (size_t i = 0; i < sizeof(s_night_lut); ++i) digest = (digest ^ lut[i]) * UINT32_C(16777619);
    for (int f = 0; f < base->phases; ++f) for (int to = 0; to < 16; ++to) for (int b = 0; b < 4; ++b) {
        unsigned packed = base->luts[(f * 16 + to) * 4 + b];
        if (b == to / 4) packed &= ~(3u << (6 - 2 * (to % 4)));
        digest = (digest ^ packed) * UINT32_C(16777619);
    }
    digest = (digest ^ NIGHT_RECIPE) * UINT32_C(16777619);
    digest = (digest ^ NIGHT_PHASES) * UINT32_C(16777619);
    return digest == UINT32_C(0xd151b466);
}

const EpdWaveform *display_reader_night_waveform(void) {
    if (!s_night_wave.num_modes) {
        const EpdWaveform *source = &E0470_FULL_WAVEFORM;
        const EpdWaveformPhases *base = e0470_waveform_phases(source, MODE_GL16);
        if (source->num_temp_ranges != 1 || !base || !base->luts || base->phase_times ||
            base->phases != E0470_FULL_GL16_FRAMES || !night_build(base)) return NULL;
        s_night_wave = (EpdWaveform){.num_modes = 1, .num_temp_ranges = 1,
            .mode_data = s_night_modes, .temp_intervals = source->temp_intervals};
    }
    return &s_night_wave;
}

/* ---- 夜间手刷白底重画 / Night manual redraw from white ---- */
static uint8_t s_night_clean_lut[NIGHT_PHASES][16][4];
static const EpdWaveformPhases s_night_clean_phases = {
    .phases = NIGHT_PHASES, .luts = &s_night_clean_lut[0][0][0], .phase_times = NULL,
};
static const EpdWaveformPhases *s_night_clean_ranges[] = {&s_night_clean_phases};
static const EpdWaveformMode s_night_clean_mode = {MODE_GL16, 1, s_night_clean_ranges};
static const EpdWaveformMode *s_night_clean_modes[] = {&s_night_clean_mode};

const EpdWaveform *display_reader_night_clean_waveform(void) {
    static EpdWaveform wave;
    if (wave.num_modes) return &wave;
    const EpdWaveform *source = display_reader_night_waveform();
    if (!source) return NULL;
    const EpdWaveformPhases *base = e0470_waveform_phases(source, MODE_GL16);
    if (source->num_temp_ranges != 1 || !base || !base->luts || base->phase_times ||
        base->phases != NIGHT_PHASES) return NULL;

    // 物理清白后不再补推等白；重画其余目标时，严格复用 27 号的迁移，不改普通翻页。
    // After the physical clear, hold white-to-white. Use recipe 27 unchanged for other redraw targets and leave ordinary turns alone.
    memcpy(s_night_clean_lut, base->luts, sizeof(s_night_clean_lut));
    for (int f = 0; f < base->phases; ++f) bg_set(s_night_clean_lut, f, 15, 15, 0);
    wave = (EpdWaveform){.num_modes = 1, .num_temp_ranges = 1,
        .mode_data = s_night_clean_modes, .temp_intervals = source->temp_intervals};
    return &wave;
}
#endif
