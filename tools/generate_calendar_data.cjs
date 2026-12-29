// SPDX-FileCopyrightText: 2026 chopper1026
// SPDX-License-Identifier: GPL-3.0-only
// 中文：从固定版本的 MIT 历法库生成离线表，不在固件内执行 JavaScript。
// English: Generate offline tables from a pinned MIT calendar library; no firmware JavaScript runtime.
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const root = path.resolve(__dirname, '..');
const input = path.join(__dirname, 'vendor/lunar-javascript/lunar.cjs');
const {Solar, LunarYear, LunarUtil} = require(input);
const serial = s => Math.round(s.getJulianDay() - 2440587.5);
const terms = '小寒 大寒 立春 雨水 惊蛰 春分 清明 谷雨 立夏 小满 芒种 夏至 小暑 大暑 立秋 处暑 白露 秋分 寒露 霜降 立冬 小雪 大雪 冬至'.split(' ');
const quote = s => JSON.stringify(s);
const array = (type, name, rows) => `static const ${type} ${name}[] = {\n${rows.join(',\n')}\n};\n`;
const months = new Map(), termDays = [], oracle = [];
for (let year = 1999; year <= 2100; ++year) {
  for (const m of LunarYear.fromYear(year).getMonths()) {
    months.set(m.getFirstJulianDay(), [Math.floor(m.getFirstJulianDay()-2440587.5), m.getYear(), m.getMonth(), m.getDayCount()]);
  }
}
const strings = [], ids = new Map();
function intern(s) {if (!ids.has(s)) {ids.set(s, strings.length); strings.push(s);} return ids.get(s);}
const pairs = [];
for (const m of LunarUtil.JIA_ZI) for (const d of LunarUtil.JIA_ZI)
  pairs.push([intern(LunarUtil.getDayYi(m,d).join(' ')), intern(LunarUtil.getDayJi(m,d).join(' '))]);
// 宜忌只随月支和日柱变化，保留一轮并核对另外四轮。
// Keep one month-branch cycle only after verifying the other four against it.
if (pairs.length !== 3600 || pairs.some(([yi,ji], i) => yi !== pairs[i%720][0] || ji !== pairs[i%720][1]))
  throw new Error('Yi/Ji no longer repeats every twelve month branches');
const folkStrings = [], folkIds = new Map();
function folkId(s) {if (!folkIds.has(s)) {folkIds.set(s, folkStrings.length); folkStrings.push(s);} return folkIds.get(s);}
const spiritPairs = [];
for (let month = 0; month < 12; ++month) for (const day of LunarUtil.JIA_ZI)
  spiritPairs.push([folkId(LunarUtil.getDayJiShen(month,day).join(' ')), folkId(LunarUtil.getDayXiongSha(month,day).join(' '))]);
const dayRoles = new Array(144), joy = new Array(10), fortune = new Array(10);
function encodeTokenLists(list, maxBytes, label) {
  const vocab = [], vmap = new Map(), offsets = [0], tokens = [];
  for (const s of list) {
    if (Buffer.byteLength(s) >= maxBytes) throw new Error(`${label} exceeds buffer (${Buffer.byteLength(s)} >= ${maxBytes})`);
    for (const word of (s ? s.split(' ') : [])) {
      if (!vmap.has(word)) {vmap.set(word, vocab.length); vocab.push(word);}
      tokens.push(vmap.get(word));
    }
    offsets.push(tokens.length);
  }
  if (vocab.length > 255) throw new Error(`${label} vocab exceeds uint8_t (${vocab.length})`);
  if (tokens.length > 65535) throw new Error(`${label} tokens exceed uint16_t (${tokens.length})`);
  return {vocab, vmap, offsets, tokens};
}
const yijiPacked = encodeTokenLists(strings, 240, 'calendar_yiji');
const folkPacked = encodeTokenLists(folkStrings, 112, 'calendar_folk');
function folkWordId(word) {
  if (!word || /\s/.test(word)) throw new Error(`Expected single folk token: ${word}`);
  if (!folkPacked.vmap.has(word)) {folkPacked.vmap.set(word, folkPacked.vocab.length); folkPacked.vocab.push(word);}
  if (folkPacked.vocab.length > 255) throw new Error(`calendar_folk vocab exceeds uint8_t (${folkPacked.vocab.length})`);
  return folkPacked.vmap.get(word);
}
for (let year = 2000; year <= 2099; ++year) {
  const table = Solar.fromYmd(year,7,1).getLunar().getJieQiTable();
  const actual = Object.values(table).filter(s => s.getYear() === year).sort((a,b) => serial(a)-serial(b));
  if (actual.length !== 24) throw new Error(`Expected 24 terms in ${year}`);
  termDays.push(actual.map(s => s.getDay()));
  for (let month = 1; month <= 12; ++month) {
    for (let day = 1; day <= 31; ++day) {
      const js = new Date(Date.UTC(year,month-1,day));
      if (js.getUTCMonth() !== month-1) break;
      const s = Solar.fromYmd(year,month,day), l = s.getLunar();
      const cycle = LunarUtil.JIA_ZI.indexOf(l.getMonthInGanZhi());
      // 2000 年一月小寒前月柱序号 12，逐日验证按节气换月。
      // January 2000 begins in cycle 12. Verify the solar-term transition for every date.
      const expected = (12 + (year-2000)*12 + month-1 + Number(day >= actual[(month-1)*2].getDay())) % 60;
      if (cycle !== expected) throw new Error(`Unexpected month cycle on ${year}-${month}-${day}`);
      const roleIndex = l.getMonthZhiIndex()*12+l.getDayZhiIndex(), stem = l.getDayGanIndex();
      if (!dayRoles[roleIndex]) dayRoles[roleIndex] = [folkWordId(l.getZhiXing()),folkWordId(l.getDayTianShen()),folkWordId(l.getDayTianShenType())];
      joy[stem] = l.getDayPositionXiDesc();fortune[stem] = l.getDayPositionFuDesc();
      if (process.argv.includes('--oracle')) oracle.push([year,month,day,l.getYear(),l.getMonth(),l.getDay(),cycle,LunarUtil.JIA_ZI.indexOf(l.getDayInGanZhi()),l.getDayYi().join(' '),l.getDayJi().join(' '),l.getDayPositionCaiDesc(),l.getDayChongDesc(),l.getDaySha(),l.getDayPositionXiDesc(),l.getDayPositionFuDesc(),l.getDayJiShen().join(' '),l.getDayXiongSha().join(' '),l.getZhiXing(),l.getDayTianShen(),l.getDayTianShenType()]);
    }
  }
}
const wrapNums = (nums, perLine = 24) => {
  const rows = [];
  for (let i = 0; i < nums.length; i += perLine) rows.push(nums.slice(i, i + perLine).join(','));
  return rows;
};
const digest = crypto.createHash('sha256').update(fs.readFileSync(input)).digest('hex');
let out = `// Generated by tools/generate_calendar_data.cjs; lunar-javascript 1.7.7 (MIT), Copyright (c) 2018 6tail.\n// Input SHA-256: ${digest}\n// 中文：生成数据勿手改，许可见 tools/vendor/lunar-javascript/LICENSE。\n// English: Do not edit generated tables; see the upstream license.\n#pragma once\n`;
// 月首日期、年偏移、有符号月份和月长各占 16、7、5、1 位。
// Use 16, 7, 5 and 1 bits for start day, year offset, signed month and month length.
const packedMonths = [...months.values()].sort((a,b)=>a[0]-b[0]).map(([start,year,month,days]) => {
  if (start < 0 || start > 65535 || year < 1998 || year > 2125 || !month || Math.abs(month) > 12 ||
      (days !== 29 && days !== 30)) throw new Error('Lunar month exceeds packed field');
  return start | ((year-1998)<<16) | ((month+12)<<23) | ((days-29)<<28);
});
const termMin = terms.map((_,i) => Math.min(...termDays.map(row => row[i])));
const deltas = new Uint8Array(termDays.length * 6);
termDays.forEach((row,year) => row.forEach((day,i) => {
  const delta = day - termMin[i];
  if (delta < 0 || delta > 3) throw new Error('Solar term day delta exceeds two bits');
  deltas[year*6 + (i>>2)] |= delta << ((i%4)*2);
}));
out += array('uint32_t', 'calendar_lunar_months', wrapNums(packedMonths, 8));
out += array('uint8_t', 'calendar_term_min', wrapNums(termMin));
out += array('uint8_t', 'calendar_term_delta', wrapNums(deltas));
out += array('char *const', 'calendar_terms', terms.map(quote));
out += array('char *const', 'calendar_ganzhi', LunarUtil.JIA_ZI.map(quote));
out += array('char *const', 'calendar_yiji_vocab', yijiPacked.vocab.map(quote));
out += array('uint16_t', 'calendar_yiji_offsets', wrapNums(yijiPacked.offsets));
out += array('uint8_t', 'calendar_yiji_tokens', wrapNums(yijiPacked.tokens));
out += `static const uint16_t calendar_yiji_pairs[720][2] = {\n${pairs.slice(0,720).map(v=>`{${v}}`).join(',\n')}\n};\n`;
if (dayRoles.filter(Boolean).length !== 144 || joy.filter(Boolean).length !== 10 || fortune.filter(Boolean).length !== 10)
  throw new Error('Incomplete daily folk tables');
out += array('char *const', 'calendar_folk_vocab', folkPacked.vocab.map(quote));
out += array('uint16_t', 'calendar_folk_offsets', wrapNums(folkPacked.offsets));
out += array('uint8_t', 'calendar_folk_tokens', wrapNums(folkPacked.tokens));
out += `static const uint16_t calendar_spirit_pairs[720][2] = {\n${spiritPairs.map(v=>`{${v}}`).join(',\n')}\n};\n`;
out += `static const uint8_t calendar_day_roles[144][3] = {\n${dayRoles.map(v=>`{${v}}`).join(',\n')}\n};\n`;
out += array('char *const', 'calendar_joy', joy.map(quote));
out += array('char *const', 'calendar_fortune', fortune.map(quote));
const dest = path.join(root, 'main/assets/calendar_data.h');
if (process.argv.includes('--check')) {if (fs.readFileSync(dest,'utf8') !== out) throw new Error('Stale calendar data');}
else fs.writeFileSync(dest,out);
const index = process.argv.indexOf('--oracle');
if (index >= 0) fs.writeFileSync(process.argv[index+1],JSON.stringify(oracle));
console.log(`Calendar 2000–2099: ${months.size} lunar months, ${strings.length} Yi/Ji lists; ${Buffer.byteLength(out)} generated bytes`);
