#!/usr/bin/env python3
"""Validate a PicoStation SD-Bootloader UF2 (RP2040). Exit 0 + UF2_WARNINGS=0 on success."""
import struct
import sys

UF2_MAGIC_START0 = 0x0A324655
UF2_MAGIC_START1 = 0x9E5D5157
UF2_MAGIC_END = 0x0AB16F30
RP2040_FAMILY_ID = 0xE48BFF56
BLOCK = 512
PAYLOAD = 256
XIP_BASE = 0x10000000
FLASH_SIZE = 2 * 1024 * 1024
PROG_AREA_END = XIP_BASE + FLASH_SIZE - 64 * 1024      # 0x101F0000
FLASH_END = XIP_BASE + FLASH_SIZE                      # 0x10200000
APP_START = XIP_BASE + 0x100                           # 0x10000100
STAGE3_BASE = PROG_AREA_END
STAGE3_END = XIP_BASE + FLASH_SIZE                     # 0x10200000


def main():
    path = sys.argv[1]
    data = open(path, "rb").read()
    warnings = []

    if len(data) % BLOCK != 0:
        warnings.append(f"file size {len(data)} not multiple of {BLOCK}")

    n = len(data) // BLOCK
    if n == 0:
        warnings.append("no blocks")

    have_stage2 = False
    have_app = False
    have_stage3 = False
    max_app_end = APP_START
    stage3_min = None
    stage3_max_end = None
    prev_bno = -1
    seen_addrs = []

    for i in range(n):
        b = data[i * BLOCK:(i + 1) * BLOCK]
        m0, m1, flags, addr, psize, bno, nblk, fam = struct.unpack("<IIIIIIII", b[:32])
        end = struct.unpack("<I", b[508:512])[0]
        if m0 != UF2_MAGIC_START0 or m1 != UF2_MAGIC_START1 or end != UF2_MAGIC_END:
            warnings.append(f"block {i}: bad magic")
            continue
        if psize != PAYLOAD:
            warnings.append(f"block {i} @0x{addr:08X}: payload {psize} != {PAYLOAD}")
        if addr % PAYLOAD != 0:
            warnings.append(f"block {i}: address 0x{addr:08X} not {PAYLOAD}-aligned")
        if (flags & 0x2000) and fam != RP2040_FAMILY_ID:
            warnings.append(f"block {i}: wrong family 0x{fam:08X}")
        if bno != i:
            warnings.append(f"block {i}: block_no={bno}")
        if nblk != n:
            warnings.append(f"block {i}: num_blocks={nblk} != {n}")
        if bno != prev_bno + 1:
            warnings.append(f"block {i}: non-sequential block_no")
        prev_bno = bno
        seen_addrs.append(addr)

        if addr + psize > FLASH_END:
            warnings.append(f"block {i} @0x{addr:08X} beyond flash end")
        if addr == XIP_BASE:
            have_stage2 = True
            if psize != 256:
                warnings.append("stage2 not 256 B")
        elif APP_START <= addr < PROG_AREA_END:
            have_app = True
            if addr + psize > PROG_AREA_END:
                warnings.append(f"app block @0x{addr:08X} invades protected last 64 KB")
            max_app_end = max(max_app_end, addr + psize)
        elif addr >= PROG_AREA_END:
            if addr < STAGE3_BASE or addr + psize > STAGE3_END:
                warnings.append(f"block @0x{addr:08X} in protected area outside stage3 range")
            else:
                have_stage3 = True
                stage3_min = addr if stage3_min is None else min(stage3_min, addr)
                stage3_max_end = addr + psize if stage3_max_end is None else max(stage3_max_end, addr + psize)

    if seen_addrs != sorted(seen_addrs):
        warnings.append("addresses not sorted")
    if len(set(seen_addrs)) != len(seen_addrs):
        warnings.append("duplicate addresses")
    if not have_stage2:
        warnings.append("missing stage2 @0x10000000")
    if not have_app:
        warnings.append("missing app @0x10000100..")
    if not have_stage3:
        warnings.append("missing stage3 @0x101F0000")
    if stage3_min is not None and stage3_min != STAGE3_BASE:
        warnings.append(f"stage3 starts @0x{stage3_min:08X} not @0x{STAGE3_BASE:08X}")
    if stage3_max_end is not None and stage3_max_end > STAGE3_END:
        warnings.append("stage3 exceeds 0x10200000")
    if max_app_end > PROG_AREA_END:
        warnings.append(f"app end 0x{max_app_end:08X} > 0x{PROG_AREA_END:08X}")

    print(f"blocks={n}")
    print(f"stage2={'OK' if have_stage2 else 'MISSING'} @0x{XIP_BASE:08X}")
    print(f"app={'OK' if have_app else 'MISSING'} @0x{APP_START:08X}..0x{max_app_end:08X} "
          f"(<=0x{PROG_AREA_END:08X})")
    print(f"stage3={'OK' if have_stage3 else 'MISSING'} @0x{STAGE3_BASE:08X}..0x{STAGE3_END:08X} "
          f"[actual 0x{(stage3_min or 0):08X}..0x{(stage3_max_end or 0):08X}]")
    print(f"UF2_WARNINGS={len(warnings)}")
    for w in warnings:
        print("WARNING:", w, file=sys.stderr)
    return 1 if warnings else 0


if __name__ == "__main__":
    sys.exit(main())
