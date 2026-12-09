#!/usr/bin/env python3
"""Merge PicoStation SD-Card Bootloader into a PicoStation app UF2.

Base app UF2 (RP2040) -> output UF2 with:
  * modified Stage 2 bootloader @ 0x10000000 (256 B, checksummed)
  * application                 @ 0x10000100 .. 0x101EFFFF  (never invades protected area)
  * Stage 3 SD bootloader        @ 0x101F0000 .. 0x101FFFFF  (last 64 KB, <= app)

Usage: uf2_merge_bootloader.py APP.uf2 BOOT2.bin BOOT3.bin OUT.uf2
"""
import struct
import sys

UF2_MAGIC_START0 = 0x0A324655
UF2_MAGIC_START1 = 0x9E5D5157
UF2_MAGIC_END = 0x0AB16F30
UF2_FLAG_FAMILY_ID_PRESENT = 0x00002000
RP2040_FAMILY_ID = 0xE48BFF56
BLOCK_SIZE = 512
PAYLOAD = 256

XIP_BASE = 0x10000000
FLASH_SIZE = 2 * 1024 * 1024
BOOTLOADER_SIZE = 64 * 1024
PROG_AREA_END = XIP_BASE + FLASH_SIZE - BOOTLOADER_SIZE      # 0x101F0000
FLASH_END = XIP_BASE + FLASH_SIZE                            # 0x10200000
APP_START = XIP_BASE + 0x100                                 # 0x10000100
STAGE3_BASE = PROG_AREA_END                                  # 0x101F0000


def read_uf2_blocks(path):
    data = open(path, "rb").read()
    if len(data) % BLOCK_SIZE != 0:
        raise SystemExit(f"error: {path} size {len(data)} not multiple of {BLOCK_SIZE}")
    blocks = []
    for i in range(len(data) // BLOCK_SIZE):
        b = data[i * BLOCK_SIZE:(i + 1) * BLOCK_SIZE]
        m0, m1, flags, addr, psize, bno, nblk, fam = struct.unpack("<IIIIIIII", b[:32])
        if m0 != UF2_MAGIC_START0 or m1 != UF2_MAGIC_START1:
            raise SystemExit(f"error: bad magic in {path} block {i}")
        end = struct.unpack("<I", b[508:512])[0]
        if end != UF2_MAGIC_END:
            raise SystemExit(f"error: bad end magic in {path} block {i}")
        payload = bytes(b[32:32 + psize])
        blocks.append({"flags": flags, "addr": addr, "psize": psize, "fam": fam, "payload": payload})
    return blocks


def make_block(addr, payload):
    payload = bytes(payload[:PAYLOAD])
    payload = payload + b"\x00" * (PAYLOAD - len(payload))
    return (struct.pack("<IIIIIIII", UF2_MAGIC_START0, UF2_MAGIC_START1,
                        UF2_FLAG_FAMILY_ID_PRESENT, addr, PAYLOAD, 0, 0, RP2040_FAMILY_ID)
            + payload + b"\x00" * (BLOCK_SIZE - 32 - PAYLOAD - 4) + struct.pack("<I", UF2_MAGIC_END))


def main():
    if len(sys.argv) != 5:
        raise SystemExit(__doc__)
    app_path, boot2_path, boot3_path, out_path = sys.argv[1:5]

    boot2 = open(boot2_path, "rb").read()
    if len(boot2) != 256:
        raise SystemExit(f"error: stage2 must be exactly 256 bytes, got {len(boot2)}")
    boot3 = open(boot3_path, "rb").read()

    app = read_uf2_blocks(app_path)

    out = []
    dropped_stage2 = 0
    dropped_protected = 0

    # stage 2 slot
    out.append((XIP_BASE, boot2[:PAYLOAD]))

    for b in app:
        addr = b["addr"]
        psize = b["psize"]
        payload = b["payload"]
        # ignore foreign-family blocks
        if (b["flags"] & UF2_FLAG_FAMILY_ID_PRESENT) and b["fam"] != RP2040_FAMILY_ID:
            continue
        if addr == XIP_BASE:
            dropped_stage2 += 1
            continue                                  # replace stage 2 with ours
        if addr + psize <= XIP_BASE:
            continue
        if addr >= PROG_AREA_END or addr + psize > PROG_AREA_END:
            raise SystemExit(
                f"error: app block @0x{addr:08X}+{psize} invades protected last 64 KB "
                f"(0x{PROG_AREA_END:08X}); reduce firmware size or disable features. "
                f"CACHED_SECS / SRAM are NOT changed.")
        if addr < APP_START:
            continue
        # split payload into 256-byte pages
        off = 0
        while off < psize:
            chunk = payload[off:off + PAYLOAD]
            page_addr = addr + off
            if page_addr >= PROG_AREA_END:
                raise SystemExit(
                    f"error: app page @0x{page_addr:08X} invades protected last 64 KB (0x{PROG_AREA_END:08X})")
            if page_addr < APP_START:
                off += PAYLOAD
                continue
            out.append((page_addr, chunk))
            off += PAYLOAD

    # stage 3 in last 64 KB
    if len(boot3) > BOOTLOADER_SIZE:
        raise SystemExit(f"error: stage3 too big ({len(boot3)} > {BOOTLOADER_SIZE})")
    addr = STAGE3_BASE
    off = 0
    while off < len(boot3):
        out.append((addr + off, boot3[off:off + PAYLOAD]))
        off += PAYLOAD

    # sort + dedup by address (later occurrences win for app, stage3 wins in protected)
    by_addr = {}
    for addr, payload in out:
        by_addr[addr] = payload
    ordered = sorted(by_addr.items())

    # ---- validation ----
    warnings = []
    if ordered[0][0] != XIP_BASE:
        warnings.append("stage2 not first")
    if ordered[0][0] + PAYLOAD != APP_START and len(ordered) > 1 and ordered[1][0] != APP_START:
        warnings.append("app does not start at 0x10000100")
    app_addrs = [a for a, _ in ordered if APP_START <= a < PROG_AREA_END]
    stage3_addrs = [a for a, _ in ordered if a >= STAGE3_BASE]
    for a, _ in ordered:
        if a + PAYLOAD > FLASH_END:
            warnings.append(f"block beyond flash end @0x{a:08X}")
        if APP_START <= a < PROG_AREA_END and a + PAYLOAD > PROG_AREA_END:
            warnings.append(f"app invades protected 64 KB @0x{a:08X}")
    if not app_addrs:
        warnings.append("no app blocks")
    if not stage3_addrs or stage3_addrs[0] != STAGE3_BASE:
        warnings.append("stage3 missing @0x101F0000")

    n = len(ordered)
    out_bytes = bytearray()
    for i, (addr, payload) in enumerate(ordered):
        blk = make_block(addr, payload)
        # patch block_no/num_blocks
        blk = bytearray(blk)
        struct.pack_into("<II", blk, 20, i, n)
        out_bytes += blk
    open(out_path, "wb").write(bytes(out_bytes))

    max_app_end = max((a + PAYLOAD for a, _ in ordered if APP_START <= a < PROG_AREA_END), default=APP_START)
    print(f"stage2 @0x{XIP_BASE:08X} (256 B)  [dropped {dropped_stage2} app stage2 block(s)]")
    print(f"app    @0x{APP_START:08X}..0x{max_app_end:08X}  ({len(app_addrs)} blocks, "
          f"{(max_app_end - APP_START) / 1024:.1f} KB)  [dropped {dropped_protected} protected block(s)]")
    print(f"stage3 @0x{STAGE3_BASE:08X}..0x{STAGE3_BASE + ((len(stage3_addrs)) * PAYLOAD):08X} "
          f"({len(stage3_addrs)} blocks, {len(boot3)} B)")
    print(f"total blocks: {n}")
    if max_app_end > PROG_AREA_END:
        warnings.append("app end beyond protected boundary")
    print(f"flash budget: app ends 0x{max_app_end:08X} <= 0x{PROG_AREA_END:08X} "
          f"({(PROG_AREA_END - max_app_end) / 1024:.1f} KB free before last 64 KB)")
    print(f"UF2_WARNINGS={len(warnings)}")
    for w in warnings:
        print("WARNING:", w, file=sys.stderr)
    return 1 if warnings else 0


if __name__ == "__main__":
    sys.exit(main())
