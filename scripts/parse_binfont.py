#!/usr/bin/env python3
"""Host-side validator for lv_font_conv bin fonts (LVGL 9 layout).

Walks the same structures lv_binfont_loader.c reads, printing the
facts the board port needs: header fields, cmap subtable layout,
loca format/count, and the exact eager-allocation footprint of
upstream lv_binfont_create_ex(dynamic_glyph_load=true).
"""

import struct
import sys

PATH = sys.argv[1] if len(sys.argv) > 1 else "cn16.bin"

data = open(PATH, "rb").read()
print(f"file: {len(data)} bytes")

# ---- head ----
length, label = struct.unpack_from("<I4s", data, 0)
assert label == b"head", label
off = 8
(version, tables_count, font_size, ascent, descent, typo_ascent, typo_descent,
 typo_line_gap, min_y, max_y, def_adv, kern_scale) = struct.unpack_from("<IHHHhHhHhhHH", data, off)
off += 4 + 2 * 11
(i2l_fmt, gid_fmt, adv_fmt, bpp, xy_bits, wh_bits, adv_bits, comp_id, subpx,
 pad) = struct.unpack_from("<10B", data, off)
off += 10
ul_pos, ul_thick = struct.unpack_from("<hH", data, off)
print(f"head: len={length} v{version} tables={tables_count} size={font_size}px")
print(f"      ascent={ascent} descent={descent} bpp={bpp} adv_fmt={adv_fmt} i2l={i2l_fmt}")
print(f"      xy_bits={xy_bits} wh_bits={wh_bits} adv_bits={adv_bits} compression={comp_id}")

# ---- cmap ----
cmaps_start = length
clen, clabel = struct.unpack_from("<I4s", data, cmaps_start)
assert clabel == b"cmap", clabel
off = cmaps_start + 8
subtables, = struct.unpack_from("<I", data, off)
off += 4
print(f"cmap: len={clen} subtables={subtables}")
cmap_data_bytes = 0
for i in range(subtables):
    data_off, range_start, range_len, gid_start, entries, ftype, _pad = \
        struct.unpack_from("<IIHHHHB", data, off + i * 16)
    extra = 0
    if ftype == 0:  # FORMAT0_FULL: u8 ofs list
        extra = entries
    elif ftype in (2, 3):  # SPARSE: u16 unicode list
        extra = entries * 2
    cmap_data_bytes += extra
    rng = f"U+{range_start:04X}..U+{range_start + range_len - 1:04X}"
    print(f"      [{i}] type={ftype} {rng} len={range_len} gid_start={gid_start} "
          f"entries={entries} data@+{data_off} (+{extra}B)")

# ---- loca ----
loca_start = cmaps_start + clen
llen, llabel = struct.unpack_from("<I4s", data, loca_start)
assert llabel == b"loca", llabel
off = loca_start + 8
loca_count, = struct.unpack_from("<I", data, off)
off += 4
if i2l_fmt == 0:
    offs = struct.unpack_from(f"<{loca_count}H", data, off)
    loca_entry = 2
else:
    offs = struct.unpack_from(f"<{loca_count}I", data, off)
    loca_entry = 4
print(f"loca: len={llen} count={loca_count} entry={loca_entry}B")

# ---- glyf ----
glyf_start = loca_start + llen
glen, glabel = struct.unpack_from("<I4s", data, glyf_start)
assert glabel == b"glyf", glabel
nbits = adv_bits + 2 * xy_bits + 2 * wh_bits
print(f"glyf: len={glen} at {glyf_start} hdr_bits={nbits} ({nbits // 8}B/glyph)")
max_bmp = 0
for i in range(loca_count - 1):
    nxt = offs[i + 1]
    bmp = nxt - offs[i] - nbits // 8
    if bmp > max_bmp:
        max_bmp = bmp
print(f"      largest bitmap: {max_bmp}B")

# ---- eager RAM of upstream loader (dynamic_glyph_load=true) ----
dsc = 12  # sizeof(lv_font_fmt_txt_glyph_dsc_t) with padding
loca_ram = loca_count * loca_entry
dsc_ram = loca_count * dsc
print("\nupstream lv_binfont_create_ex(dynamic) eager RAM:")
print(f"  loca table : {loca_ram:>7} B")
print(f"  glyph dsc  : {dsc_ram:>7} B  ({dsc}B x {loca_count})")
print(f"  cmap data  : {cmap_data_bytes:>7} B")
print(f"  + font/structs ~ 0.5 KB")
print(f"  TOTAL      : {loca_ram + dsc_ram + cmap_data_bytes} B")
