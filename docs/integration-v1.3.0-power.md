# Integration notes: low-power branch on upstream v1.3.0

Date: 2026-12-06

## Branch topology

| ref | commit | content |
| --- | --- | --- |
| `upstream/main` | `28831c89` | v1.3.0, untouched |
| `power-1.1.3` | `966f2ae` | low-power work rebased on the v1.1.3 tag `40f2b14`; kept as the 1.1.3-based line |
| `power-integration` / `main` | PR tip | `28831c89` (v1.3.0) merged with `966f2ae` (power), plus the attribution fix in this commit |

Two merge commits are involved:

* `2a437c8d` - power merged onto upstream v1.2.8 (`32e5d8e9`).
* `40d49d0d` - that result merged onto upstream v1.3.0 (`28831c89`), which is the
  merge GitHub resolves for PR chopper1026/mogo-e4p#2.
* the PR tip adds this document and the PROVENANCE/POWER attribution fix.

## Conflict handling

`git merge-file` (base = v1.1.3 `40f2b14`) flagged 44 conflicting files; every one was
resolved by hand and the whole tree was then checked for conflict markers and for
calls to identifiers that do not exist anywhere in the merged tree. 138 files differ
from upstream v1.3.0 (127 carried over from the v1.2.8 merge, 11 new power files).

Where the two sides disagreed, the rule was: upstream owns device/rendering
behaviour, power owns its own power policy and transport.

### Upstream wins

* `main/display/display_reader_waveform.c` - upstream's frozen 12-04/12-06 waveform
  revision (`BG_TRIM_SAT_CUT`, 33 phases, black push at the tail) and
  `bg_copy_white_column()`; power's `bg_boost_white_column()` was already gone in
  upstream, power's `water_fast_table` is kept as a second function.
* `components/wifi_transfer/wifi_transfer.c` route table - upstream's `httpd_uri_t
  routes[]` with the `http.max_uri_handlers` static assert; power's per-request
  counting is kept on top of it.
* `main/font/ttf_font.{c,h}` - upstream's font streaming API kept, power's
  `ttf_font_suspend_io`/`ttf_font_resume_io` kept beside it.
* `main/apps/app_transfer.c` - upstream's transfer screens (CloudZao entry removed
  upstream, so it is not resurrected here), power's `transfer_header()` signature
  kept because other power code calls it with 4 arguments.
* `docs/CHANGELOG.md` - upstream history first, power's three v1.1.3 sections after
  it.
* host tests under `tools/` - upstream's compile lines (they reference upstream
  files such as `main/ui/ui_image_dither.c`).

### Power wins

* `main/power/{power_policy,sleep}.{c,h}`, `main/ui/ui_wake_text.{c,h}` - power only.
* `components/board_support/board_sd.c` / `include/board_sd.h` - `book_suspend_io`
  and `book_resume_io` for SD power gating.
* `main/ota/ota_auto.c`, `main/time/time_service.c`, `main/services/network_service.c`
  - power's offline-time / auto-Wi-Fi guards.
* `components/ble_page_turner/src/ble_page_turner.c` - reconnect backoff 4/8/16/32/60 s.
* `main/book/*.c` - power's TXT/EPUB reading changes.
* `sdkconfig.defaults` - `CONFIG_PM_ENABLE` and the two power-only bootloader keys.
  Upstream's `CONFIG_COMPILER_OPTIMIZATION_SIZE=y` and silent assertions are kept
  (they protect the 5 MiB OTA slot); power's PERF setting was a v1.1.3 default that
  upstream had already removed.

## Licensing

Power's sleep/PM policy and the SD power-gating helpers are first-party work written
in this repository for the mogo S31 board; they are not a port from another project
and carry no third-party license obligations. Upstream re-licensed the tree to
GPL-3.0-only in `8f593452`, so the power files are marked Apache-2.0 with
`SPDX-FileCopyrightText: 2026 mmmtex`, matching the rest of the first-party code.
PROVENANCE.md and docs/development/guides/POWER.md were corrected in this commit to
drop the earlier "ported from kiikoread" attribution.

## Verification

No ESP-IDF toolchain on the workstation, so the merged tree was checked statically:
conflict-marker scan, brace balance per file, and a whole-tree scan for calls to
undefined identifiers. Host tests in `tools/` still need a CI run.
