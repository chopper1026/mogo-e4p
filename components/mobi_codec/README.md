# MOBI / KF8 Decoders

## PalmDOC (`palm_doc.c`)

Only the bounded read-only PalmDOC algorithm from libmobi 0.12 is included.
Upstream: https://github.com/bfabiszewski/libmobi
Commit: `906274205c11944b628da1c553b255acb1af7c55`.

`palm_doc.c` is an adapted subset of `src/compression.c` and `src/buffer.c`.
It uses caller-owned buffers, rejects invalid/zero-distance back references,
and has no encryption, file loading, writing or XML dependencies.
The original copyright and LGPL-3.0-or-later terms are retained. See
`COPYING` and `COPYING.LESSER`.

## HUFF/CDIC (`huff_cdic.c`)

`huff_cdic.c` is an original clean-room read-only HUFF/CDIC decoder written
against the public Mobipocket/KF8 binary specification (`GPL-3.0-only`).
It runs inside a single caller-owned workspace buffer with no internal heap
allocations, caps CDIC data at 1 MiB and phrase entries at 65,536, and bounds
recursive phrase expansion to depth 32.

## Distribution Notice

The firmware's original code has separate terms (see root `LICENSE`). Before
distributing a statically linked firmware, supply the corresponding source,
notices and relinking materials required by LGPL section 4 for `palm_doc.c`,
including the applicable application object code/toolchain information. Do not
restrict libmobi or its independently granted rights.
Local build/test success does not establish release-license compliance.
