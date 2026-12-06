/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "epdiy.h"

/// 普通纯文字翻页：白底到中灰的少量回浅脉冲提前，to=0 补回原厂 18 次推黑，
/// 未变纯黑 (0,0) 在 15→0 末尾补 4 拍单向推黑以消除新旧字重叠发花。
/// Plain text turns: advance a few gray-edge settling pulses, restore the vendor's
/// 18 black pushes for to=0, and reinforce unchanged black (0,0) on the last four 15->0 pushes.
const EpdWaveform* display_reader_text_waveform(void);

/// 阅读页整页输出：原厂 GL16 序列，纯白目标沿用主页水波纹的完整擦白列，
/// to=0 同样补回 18 次推黑。
/// Full reader pages: vendor GL16 sequences with the main-page water whitening for
/// pure-white targets and the same 18 black pushes for to=0.
const EpdWaveform* display_reader_page_waveform(void);

/// 与背景设置无关的同一张整页表：归一表的基底，整屏归一后的字芯墨度不随背景开关变化。
/// The same page table regardless of the background setting: the normalize table builds
/// on it, so glyph ink after a whole-screen pass does not follow the background switch.
const EpdWaveform* display_reader_ink_waveform(void);

/// 水波纹翻页：原厂 GL16 表加 to=0 的 18 次推黑，再左对齐到第 0 相并保持相等对；
/// 37 相与白列不变，错相 8 带的拍数与节拍也不变。设置阅读背景时自动换用背景派生表。
/// Water turns: the vendor GL16 table plus 18 black pushes for to=0, then left-aligned to
/// phase 0 with equal pairs held; the 37 phases and the white column stay put, as do the
/// staggered eight-band tick count and its cadence. Switches to the background derivative
/// while a reading background is set.
const EpdWaveform* display_reader_water_waveform(void);

/// 未对齐的水波纹基底（原厂迁移顺序 + 补黑）：供统一目录显式选择，也是背景/插图派生表的基底。
/// / The unaligned water base (vendor order plus the black boost): explicit catalog selection and
/// the base of the background and illustration derivatives.
const EpdWaveform* display_reader_water_base_waveform(void);

/// 背景页派生表：在水波纹表上仅再裁擦除与白饱和（33 相，不二次裁黑饱和），to=0 增黑 18 拍，
/// 全部 to=1..14 完整保留与无背景表一致的 13 拍（to=4 为 12 拍）黑饱和段，未变纯黑 (0,0)
/// 在 15→0 末尾补 4 拍单向推黑以消除方格/点阵或旧字重合灰点，深色对剥前导擦白、其余非白等灰保持。
/// 白列黑→白连续 21 拍、灰→白沿用主页水波纹单向序列，末尾保持 3 相。
/// page 与 water accessor 在背景开启时都会返回这张表。
/// Background derivative: 33-phase second-pass trim of the water table on erase and white
/// saturation only (no second black-saturation cut), keeping 18-push to=0, full 13-push
/// (12 for to=4) black saturation across every to=1..14 pair, and 4 trailing darken pushes on
/// unchanged black (0,0) aligned to 15->0 to eliminate gray dots over grid/dots or prior text,
/// while stripping dark-pair erase and holding non-black equal grays. The white column uses
/// 21 black-to-white pushes and the main-water one-way gray-to-white runs before three holds.
/// Both page and water accessors return it while a background is set.
const EpdWaveform* display_reader_bg_waveform(void);

/// 插图页派生表：与背景表同源，但深色对保留前导擦白（旧字落到图片灰也从白轨落位），
/// 相等对仍置保持（脏区膨胀带上的未变化像素不再被黑白往返推出一圈细线）。
/// Illustration derivative: same base as the background table, but dark pairs keep their
/// leading erase so old glyphs settle on an image gray from the white rail. Equal pairs still
/// hold, so the unchanged pixels that dilation drags along no longer take a white-black trip
/// that draws a thin outline.
const EpdWaveform* display_reader_image_waveform(void);

// 原表中 2→0 与 3→0 逐相相同，可腾出一个差分编码表示栏位保持。
// Full GC16 drives 2→0 and 3→0 identically in every phase, freeing a difference code for stationary chrome.
enum { DISPLAY_COMIC_HOLD = 0x02, DISPLAY_COMIC_EQUIVALENT = 0x03 };

/// 仅将保留编码置为保持；构造失败时返回完整 GC16 原表。
/// Hold only the reserved code. Return the original full GC16 table if construction fails.
const EpdWaveform* display_reader_comic_waveform(void);

#if MOGO_READER_NIGHT_27
/// 返回唯一的 27 号夜间纯文字表；源表未通过核对时返回空。/ Return the fixed night text recipe 27, or null if the source table fails validation.
const EpdWaveform *display_reader_night_waveform(void);
/// 返回夜间清白后的 27 号 GL16 重画表，白到白保持。/ Recipe-27 GL16 redraw table after a white clear, holding white-to-white pixels.
const EpdWaveform *display_reader_night_clean_waveform(void);
#endif
