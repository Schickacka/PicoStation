#!/usr/bin/env python3
"""Build picomanager/assets/cheats_db.zip from DuckStation chtdb.

Filters every cheat block so only entries 100% supported by PicoMenu's
GameShark engine (picomenu/src/pm_cheats.c) are included:
  - Supported opcodes: 0x80, 0x30, 0x50, 0x10, 0x11, 0x20, 0x21,
                       0xC0, 0xC1, 0xC2, 0xD0..0xD6, 0xE0..0xE3
  - Max 128 cheat blocks per file
  - Max 256 code lines per file
  - Max 6144 bytes (3 * 2048 B PicoMenu transfer buffer) per file
"""

from __future__ import annotations

import io
import re
import sys
import urllib.request
import zipfile
from pathlib import Path

SUPPORTED_OPS = {
    0x80, 0x30, 0x50,
    0x10, 0x11, 0x20, 0x21,
    0xC0, 0xC1, 0xC2,
    0xD0, 0xD1, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6,
    0xE0, 0xE1, 0xE2, 0xE3,
}

MAX_CHEATS = 128
MAX_CODES = 256
MAX_BYTES = 3 * 2048

CODE_RE = re.compile(r"^\s*([0-9A-Fa-f]{8})\s+([0-9A-Fa-f]{4})\s*(?:[#;/].*)?$")
SERIAL_RE = re.compile(r"^([A-Z]{4}-\d{5})\.cht$", re.IGNORECASE)


def convert_duckstation_cht(raw_text: str) -> str:
    blocks = []
    cur_title = None
    cur_codes = []
    cur_valid = True

    def flush():
        if cur_title and cur_valid and cur_codes:
            blocks.append((cur_title, list(cur_codes)))

    for raw_line in raw_text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith((";", "#", "//")):
            continue
        if line.startswith("[") and line.endswith("]") and len(line) > 2:
            flush()
            title = line[1:-1].strip()
            if title.startswith("*"):
                title = title[1:].strip()
            # Keep title single-line, ASCII/Latin-1 friendly, max 47 chars (PicoMenu CheatItem.name[48])
            title = re.sub(r"[\r\n\[\]]+", " ", title).strip()[:47]
            cur_title = title
            cur_codes = []
            cur_valid = bool(title)
            continue

        if cur_title is None:
            continue

        low = line.lower()
        if "=" in line:
            key = low.split("=", 1)[0].strip()
            if key in ("option", "optionrange"):
                # Option-parameterized DuckStation cheats require user selection; drop the whole block.
                cur_valid = False
                continue
            if key in ("type", "activation", "description", "author", "note"):
                continue

        m = CODE_RE.match(line)
        if not m:
            # Unsupported line (e.g. DuckStation F4xxxxxx 8-byte codes, 32-bit, multi-tap, etc.)
            cur_valid = False
            continue

        addr_hex = m.group(1).upper()
        val_hex = m.group(2).upper()
        op = int(addr_hex[:2], 16)
        if op not in SUPPORTED_OPS:
            cur_valid = False
            continue
        cur_codes.append(f"{addr_hex} {val_hex}")

    flush()

    if not blocks:
        return ""

    out_parts = []
    total_bytes = 0
    total_codes = 0
    for title, codes in blocks:
        if len(out_parts) >= MAX_CHEATS:
            break
        if total_codes + len(codes) > MAX_CODES:
            continue
        chunk = f"[{title}]\n" + "\n".join(codes) + "\n\n"
        chunk_bytes = chunk.encode("latin-1", errors="replace")
        if total_bytes + len(chunk_bytes) > MAX_BYTES - 16:
            break
        out_parts.append(chunk_bytes.decode("latin-1"))
        total_codes += len(codes)
        total_bytes += len(chunk_bytes)

    return "".join(out_parts)


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    out_zip = root / "picomanager" / "assets" / "cheats_db.zip"
    url = "https://github.com/duckstation/chtdb/archive/refs/heads/master.zip"

    src_zip_arg = Path(sys.argv[1]) if len(sys.argv) > 1 else None
    if src_zip_arg and src_zip_arg.is_file():
        zip_bytes = src_zip_arg.read_bytes()
    else:
        print(f"Downloading {url} ...")
        req = urllib.request.Request(url, headers={"User-Agent": "PicoStation-Build/2.4"})
        with urllib.request.urlopen(req, timeout=60) as resp:
            zip_bytes = resp.read()
        print(f"Downloaded {len(zip_bytes)} bytes")

    in_zf = zipfile.ZipFile(io.BytesIO(zip_bytes), "r")
    kept = 0
    skipped_empty = 0

    out_zip.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as oz:
        seen = set()
        for info in sorted(in_zf.infolist(), key=lambda i: i.filename):
            if info.is_dir():
                continue
            parts = Path(info.filename).parts
            if "cheats" not in parts:
                continue
            m = SERIAL_RE.match(Path(info.filename).name)
            if not m:
                continue
            serial = m.group(1).upper()
            if serial in seen:
                continue
            raw_text = in_zf.read(info).decode("utf-8", errors="replace")
            converted = convert_duckstation_cht(raw_text)
            if not converted:
                skipped_empty += 1
                continue
            oz.writestr(f"{serial}.cht", converted.encode("latin-1", errors="replace"))
            seen.add(serial)
            kept += 1

    print(f"Generated {out_zip} ({out_zip.stat().st_size} bytes): {kept} games kept, {skipped_empty} empty/unsupported skipped.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
