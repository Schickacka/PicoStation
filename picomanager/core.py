#!/usr/bin/env python3
"""
PicoManager Core — Open-source SD Card Manager & Audio Encoder for PicoStation 2.9 (PicoManager 2.6.1).

Features:
- PS1 ISO9660 GameID extraction from .cue/.bin (SYSTEM.CNF -> SLUS-00748)
- Cover (.cov 128x128 8bpp), Cheat (.cht), and LibCrypt (.lsd) auto-installer
- Custom PNG/JPG -> .cov (16,896 B) and background.raw (77,312 B) converters
- config.ini reader/writer (100% compatible with PicoMenu PM & Release 2.0 PU-20)
- PicoPlayer Audio Encoder (LAME MP3 320 CBR / VBR V0 & WAV 44.1 kHz 16-bit Stereo)
  with free zero-key online ID3 auto-tagging (iTunes Search + MusicBrainz)
"""

from __future__ import annotations

import hashlib
import messages
import json
import os
import platform
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unicodedata
import urllib.parse
import urllib.request
import xml.etree.ElementTree as ET
import zipfile
import zlib
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Dict, List, Optional, Tuple

try:
    from PIL import Image
except ImportError:
    Image = None  # type: ignore

AUDIO_EXTS = {".mp3", ".wav", ".flac", ".ogg", ".m4a", ".opus", ".aac", ".wma", ".aiff", ".aif"}
FFMPEG_DOWNLOAD_URL = "https://ffmpeg.org/download.html"


def get_app_dir() -> Path:
    """Returns the folder containing the PicoManager executable (or core.py when running from source)."""
    if getattr(sys, "frozen", False):
        return Path(sys.executable).resolve().parent
    return Path(__file__).resolve().parent


def _subprocess_kwargs() -> Dict[str, object]:
    """Always decode ffmpeg/ffprobe output as UTF-8 and hide Windows console flashes."""
    kw: Dict[str, object] = {"encoding": "utf-8", "errors": "replace"}
    if sys.platform.startswith("win"):
        kw["creationflags"] = getattr(subprocess, "CREATE_NO_WINDOW", 0x08000000)
    return kw


def _find_media_tool(tool_name: str) -> Optional[str]:
    """
    Locates ffmpeg / ffprobe in priority order:
      1) <PicoManager dir>/ffmpeg/<tool>[.exe]
      2) <PicoManager dir>/ffmpeg/bin/<tool>[.exe]
      3) <PicoManager dir>/<tool>[.exe]
      4) <cwd>/ffmpeg/[bin/]<tool>[.exe]
      5) System PATH via shutil.which()
    """
    exe_name = f"{tool_name}.exe" if sys.platform.startswith("win") else tool_name
    app_dir = get_app_dir()
    cwd = Path.cwd()
    candidates = [
        app_dir / "ffmpeg" / exe_name,
        app_dir / "ffmpeg" / "bin" / exe_name,
        app_dir / exe_name,
        cwd / "ffmpeg" / exe_name,
        cwd / "ffmpeg" / "bin" / exe_name,
    ]
    for cand in candidates:
        try:
            if cand.is_file():
                return str(cand)
        except OSError:
            continue
    return shutil.which(tool_name)


def find_ffmpeg() -> Optional[str]:
    return _find_media_tool("ffmpeg")


def find_ffprobe() -> Optional[str]:
    return _find_media_tool("ffprobe")

# Languages matching picomenu/src/pm_lang.c
LANGUAGES: List[Tuple[int, str]] = [
    (8, "Português (BR)"),
    (0, "English"),
    (2, "Español"),
    (1, "Deutsch"),
    (3, "Français"),
    (5, "Italiano"),
    (11, "Nederlands"),
]

# Controller bit indices matching picomenu/src/controller.h & pm_config.c
# (Square is reserved for PicoPlayer; Start is excluded from Open/Back)
BUTTON_OPTIONS: List[Tuple[int, str]] = [
    (14, "× (Cruz)"),
    (13, "○ (Círculo)"),
    (12, "△ (Triângulo)"),
]

PU20_PRESET = {
    "background": "080828",
    "frame":      "3141C5",
    "filelist":   "222662",
    "cursor":     "4C5EF0",
    "text":       "FFFFFF",
}

PM_CLASSIC_PRESET = {
    "background": "000020",
    "frame":      "FFFFFF",
    "filelist":   "000040",
    "cursor":     "800000",
    "text":       "FFFFFF",
}


@dataclass
class MenuConfigData:
    background: str = "080828"
    frame: str = "3141C5"
    filelist: str = "222662"
    cursor: str = "4C5EF0"
    text: str = "FFFFFF"
    style: int = 0          # 0 = com capas, 1 = tela cheia
    wallpaper: int = 0      # 0 = desativado (anéis PU-20), 1 = background.raw
    actopen: int = 14       # X
    actback: int = 13       # Circle
    lang: int = 8           # PT-BR
    screensaver: int = 60   # Segundos para protetor de tela DVD (0 = desligado)
    # PicoStation Release 2.4 hybrid-save keys (backward compatible; old config.ini OK)
    theme: int = 0          # 0 PlayStation,1 PSone,2 Midnight/OLED,3 Personalizado
    opt_overclock: int = 1  # Opção padrão de boot: Overclock
    opt_edc: int = 1        # Opção padrão de boot: Correção EDC
    opt_bootsector: int = 1 # Opção padrão de boot: Correção Bootsector
    save_target: int = 0    # 0 SD(config.ini), 1 Memory Card Slot1
    autostart: int = 0      # 0 desativado, 3/5/10 segundos para autoinicio do ultimo jogo
    ppskin: int = 0         # 0 PU-20 (clássico), 1 Studio Prata (claro)
    rev: int = 0            # Contador monotônico para sync SD<->MC<->PicoManager
    crc32: int = 0          # CRC32 (IEEE) do corpo canônico (sem rev/crc32)
    snow: int = 1           # 0=Desligado, 1=Natal (neve), 2=Ano Novo (fogos)
    latest: str = ""        # Tag da ultima release iniciada (ex.: "2.9")


SEASON_RELEASE_TAG = "2.9"
SEASON_RELEASE_DEFAULT = 2


@dataclass
class ScanStats:
    cues_found: int = 0
    covers_copied: int = 0
    folder_covers_copied: int = 0
    cheats_copied: int = 0
    lsds_copied: int = 0
    missing_covers: int = 0
    errors: int = 0


# ---------------------------------------------------------------------------
# PS1 GameID extraction from .cue / .bin (ISO9660 Track 1 -> SYSTEM.CNF)
# ---------------------------------------------------------------------------

_CUE_FILE_RE = re.compile(r'FILE\s+"([^"]+)"|FILE\s+(\S+)', re.IGNORECASE)
_BOOT_ID_RE = re.compile(r'([A-Z]{4})[_-](\d{3})\.?(\d{2})', re.IGNORECASE)


def find_first_bin_from_cue(cue_path: Path) -> Optional[Path]:
    try:
        text = cue_path.read_text(encoding="utf-8", errors="ignore")
    except OSError:
        return None
    for line in text.splitlines():
        m = _CUE_FILE_RE.search(line)
        if m:
            fname = m.group(1) or m.group(2)
            cand = cue_path.parent / fname
            if cand.is_file():
                return cand
            # Case-insensitive fallback on Linux
            low = fname.lower()
            for child in cue_path.parent.iterdir():
                if child.name.lower() == low and child.is_file():
                    return child
    return None


def _read_iso_sector(fp, lba: int, raw_2352: bool) -> bytes:
    if raw_2352:
        fp.seek(lba * 2352)
        sec = fp.read(2352)
        if len(sec) < 2352:
            return b""
        # Mode 2 Form 1 user data starts at +24; Mode 1 at +16
        mode = sec[15]
        return sec[24:24 + 2048] if mode == 2 else sec[16:16 + 2048]
    fp.seek(lba * 2048)
    return fp.read(2048)


def extract_game_id_from_cue(cue_path: Path) -> Optional[str]:
    bin_path = find_first_bin_from_cue(cue_path)
    if not bin_path:
        return None
    try:
        with bin_path.open("rb") as fp:
            hdr = fp.read(16)
            raw_2352 = (len(hdr) >= 12 and hdr[:12] == b"\x00" + b"\xff" * 10 + b"\x00")
            pvd = _read_iso_sector(fp, 16, raw_2352)
            if len(pvd) < 190 or pvd[1:6] != b"CD001":
                return None
            # Root directory record at offset 156
            root_lba = struct.unpack_from("<I", pvd, 156 + 2)[0]
            root_size = struct.unpack_from("<I", pvd, 156 + 10)[0]
            root_sectors = max(1, min(8, (root_size + 2047) // 2048))

            sys_lba = None
            sys_size = 0
            for s in range(root_sectors):
                sec = _read_iso_sector(fp, root_lba + s, raw_2352)
                off = 0
                while off + 34 <= len(sec):
                    rec_len = sec[off]
                    if rec_len == 0 or off + rec_len > len(sec):
                        break
                    name_len = sec[off + 32]
                    if rec_len < 33 + name_len or off + 33 + name_len > len(sec):
                        off += rec_len
                        continue
                    name = sec[off + 33:off + 33 + name_len].decode("ascii", errors="ignore").upper()
                    if name.startswith("SYSTEM.CNF"):
                        sys_lba = struct.unpack_from("<I", sec, off + 2)[0]
                        sys_size = struct.unpack_from("<I", sec, off + 10)[0]
                        break
                    off += rec_len
                if sys_lba is not None:
                    break

            if sys_lba is None:
                return None
            cnf_data = _read_iso_sector(fp, sys_lba, raw_2352)[: max(256, min(2048, sys_size))]
            cnf_text = cnf_data.decode("ascii", errors="ignore")
            m = _BOOT_ID_RE.search(cnf_text)
            if m:
                return f"{m.group(1).upper()}-{m.group(2)}{m.group(3)}"
    except (OSError, struct.error, IndexError, ValueError):
        return None
    return None


# ---------------------------------------------------------------------------
# PS1 Image Converters (.cov 128x128 8bpp & background.raw 320x240 8bpp)
# ---------------------------------------------------------------------------

def _rgb888_to_ps1_rgb555(r: int, g: int, b: int) -> int:
    return ((r >> 3) & 0x1F) | (((g >> 3) & 0x1F) << 5) | (((b >> 3) & 0x1F) << 10)


def convert_image_to_cov(src_image: Path, dst_cov: Path) -> None:
    """Converts any PNG/JPG/WebP to PicoStation 128x128 8bpp .cov (16,896 bytes).

    PS1 8bpp CLUT rules:
      - Index 0 is reserved for transparency (CLUT word 0x0000).
      - Source pixels with alpha < 128 become index 0.
      - Opaque pixels are quantized to up to 255 colors (indices 1..255)
        using median-cut + Floyd-Steinberg dithering, excluding transparent
        pixels from the palette.
      - Opaque colors whose RGB555 is 0x0000 (pure black) get STP bit 0x8000
        set so the PS1 GPU does not treat them as transparent.
    """
    if Image is None:
        raise RuntimeError(messages.t("pil_missing"))

    # Resize in RGBA space: Pillow premultiplies alpha during LANCZOS resampling,
    # so transparent pixels neither lose alpha nor bleed RGB into opaque edges.
    with Image.open(src_image) as im:
        rgba = im.convert("RGBA").resize((128, 128), Image.Resampling.LANCZOS)
    px = list(rgba.getdata())
    opaque_rgb = [p[:3] for p in px if p[3] >= 128]

    clut = bytearray(512)          # entry 0 stays 0x0000 (transparent)
    pixels = bytearray(128 * 128)  # index 0 (transparent) by default

    if opaque_rgb:
        # 1) Build the palette from opaque pixels only.
        strip = Image.new("RGB", (len(opaque_rgb), 1))
        strip.putdata(opaque_rgb)
        pal_ref = strip.quantize(colors=255, method=Image.Quantize.MEDIANCUT)
        palette = list(pal_ref.getpalette() or [])
        if len(palette) < 255 * 3:
            palette.extend([0] * (255 * 3 - len(palette)))

        # 2) Map the full 128x128 frame to that fixed palette with Floyd-Steinberg
        #    dithering (MEDIANCUT itself ignores the dither flag).
        fill = opaque_rgb[0]
        rgb_img = Image.new("RGB", (128, 128))
        rgb_img.putdata([p[:3] if p[3] >= 128 else fill for p in px])
        dithered = rgb_img.quantize(palette=pal_ref, dither=Image.Dither.FLOYDSTEINBERG)
        indices = dithered.tobytes()

        # 3) Palette color j maps to CLUT/pixel index j + 1 (reserve index 0).
        for j in range(255):
            r, g, b = palette[j * 3], palette[j * 3 + 1], palette[j * 3 + 2]
            word = _rgb888_to_ps1_rgb555(r, g, b)
            if word == 0x0000:
                word = 0x8000  # STP=1: opaque black instead of GPU-transparent
            struct.pack_into("<H", clut, (j + 1) * 2, word)

        for i, p in enumerate(px):
            if p[3] >= 128:
                pixels[i] = indices[i] + 1  # 1..255; lower indices stay transparent

    assert len(pixels) == 16384
    dst_cov.parent.mkdir(parents=True, exist_ok=True)
    dst_cov.write_bytes(bytes(clut) + bytes(pixels))


def convert_image_to_wallpaper(src_image: Path, dst_raw: Path) -> None:
    """Converts any PNG/JPG to PicoStation 320x240 8bpp background.raw (77,312 bytes)."""
    if Image is None:
        raise RuntimeError(messages.t("pil_missing"))
    img = Image.open(src_image).convert("RGB").resize((320, 240), Image.Resampling.LANCZOS)
    pal_img = img.quantize(colors=256, method=Image.Quantize.MEDIANCUT)
    palette = list(pal_img.getpalette() or [])
    if len(palette) < 768:
        palette.extend([0] * (768 - len(palette)))
    clut = bytearray(512)
    for i in range(256):
        r, g, b = palette[i * 3], palette[i * 3 + 1], palette[i * 3 + 2]
        struct.pack_into("<H", clut, i * 2, _rgb888_to_ps1_rgb555(r, g, b))
    raw = pal_img.tobytes()
    # Split into 256x240 left strip + 64x240 right strip (matching pmWallpaperLoad)
    left = bytearray(256 * 240)
    right = bytearray(64 * 240)
    for y in range(240):
        row = raw[y * 320:(y + 1) * 320]
        left[y * 256:(y + 1) * 256] = row[:256]
        right[y * 64:(y + 1) * 64] = row[256:320]
    dst_raw.parent.mkdir(parents=True, exist_ok=True)
    dst_raw.write_bytes(bytes(clut) + bytes(left) + bytes(right))


# ---------------------------------------------------------------------------
# SD Card Cover / Cheat / LSD Scanner
# ---------------------------------------------------------------------------

def _decode_cov_rgba(cov_path: Path) -> Optional[Tuple[List[Tuple[int, int, int, int]], bytes]]:
    """Reads .cov (16,896 B or 16,912 B with 16B GameID trailer) into RGBA palette + pixels."""
    if not cov_path.is_file():
        return None
    try:
        data = cov_path.read_bytes()
    except OSError:
        return None
    if len(data) < 16896:
        return None
    pal: List[Tuple[int, int, int, int]] = []
    for i in range(256):
        w = struct.unpack_from("<H", data, i * 2)[0]
        if w == 0x0000:
            pal.append((0, 0, 0, 0))  # PS1 GPU transparent texel
        else:
            r = (w & 0x1F) << 3
            g = ((w >> 5) & 0x1F) << 3
            b = ((w >> 10) & 0x1F) << 3
            pal.append((r, g, b, 255))
    return pal, data[512:16896]


def decode_cov_to_ppm(cov_path: Path, background: Tuple[int, int, int] = (0, 0, 0)) -> Optional[bytes]:
    """Decodes a PicoStation .cov into raw PPM (P6) bytes for tk.PhotoImage.

    Transparent texels (CLUT word 0x0000) are composited over `background`."""
    try:
        decoded = _decode_cov_rgba(cov_path)
        if decoded is None:
            return None
        pal, px = decoded
        br, bg, bb = background
        rgb = bytearray(128 * 128 * 3)
        for idx, ci in enumerate(px):
            r, g, b, a = pal[ci]
            if a == 0:
                r, g, b = br, bg, bb
            rgb[idx * 3]     = r
            rgb[idx * 3 + 1] = g
            rgb[idx * 3 + 2] = b
        return b"P6\n128 128\n255\n" + bytes(rgb)
    except Exception:
        return None


def decode_cov_to_pil(cov_path: Path):
    """Decodes a PicoStation .cov into a PIL RGBA Image (alpha 0 for transparent texels)."""
    if Image is None:
        return None
    try:
        decoded = _decode_cov_rgba(cov_path)
        if decoded is None:
            return None
        pal, px = decoded
        rgba = bytearray(128 * 128 * 4)
        for idx, ci in enumerate(px):
            r, g, b, a = pal[ci]
            rgba[idx * 4]     = r
            rgba[idx * 4 + 1] = g
            rgba[idx * 4 + 2] = b
            rgba[idx * 4 + 3] = a
        return Image.frombytes("RGBA", (128, 128), bytes(rgba))
    except Exception:
        return None


def list_storage_drives(include_fixed: bool = False) -> List[Tuple[str, str]]:
    """
    Returns list of (mount_path, display_label) for mounted drives.
    By default returns only removable drives (SD cards / USB).
    """
    drives: List[Tuple[str, str]] = []
    sys_name = platform.system()

    if sys_name == "Linux":
        try:
            data = None
            for cols in ("NAME,RM,HOTPLUG,MOUNTPOINTS,LABEL,SIZE,TYPE",
                         "NAME,RM,HOTPLUG,MOUNTPOINT,LABEL,SIZE,TYPE"):
                res = subprocess.run(["lsblk", "-J", "-o", cols],
                                     capture_output=True, text=True, timeout=5, check=False)
                if res.returncode == 0 and res.stdout:
                    data = json.loads(res.stdout)
                    break
            if data:
                def _walk(nodes, parent_rm=False):
                    for n in nodes or []:
                        rm = bool(n.get("rm")) or parent_rm
                        mps = n.get("mountpoints") or ([n.get("mountpoint")] if n.get("mountpoint") else [])
                        for mp in mps:
                            if mp and mp not in ("/", "/boot", "/boot/efi", "[SWAP]"):
                                if include_fixed or rm:
                                    lbl = n.get("label") or Path(mp).name or n.get("name", "")
                                    sz = n.get("size") or ""
                                    tag = "SD/USB" if rm else messages.t("fixed")
                                    drives.append((mp, f"[{tag}] {lbl} ({sz}) — {mp}"))
                        _walk(n.get("children"), rm)
                _walk(data.get("blockdevices"))
        except Exception:
            pass
    elif sys_name == "Darwin":
        # macOS: mounted external volumes show up in mount(8) as /Volumes/<name>.
        try:
            res = subprocess.run(["mount"], capture_output=True, text=True, timeout=5, check=False)
            if res.returncode == 0:
                for line in res.stdout.splitlines():
                    if " on /Volumes/" in line:
                        mp = line.split(" on ", 1)[1].split(" (", 1)[0]
                        drives.append((mp, f"[SD/USB] {Path(mp).name} — {mp}"))
                    elif include_fixed and " on / " in line:
                        drives.append(("/", messages.t("fixed_root")))
        except Exception:
            pass
    elif sys_name == "Windows":
        try:
            import ctypes
            bitmask = ctypes.windll.kernel32.GetLogicalDrives()
            for i in range(26):
                if bitmask & (1 << i):
                    letter = f"{chr(65 + i)}:\\"
                    dtype = ctypes.windll.kernel32.GetDriveTypeW(letter)
                    # 2 = DRIVE_REMOVABLE, 3 = DRIVE_FIXED
                    if dtype == 2 or (include_fixed and dtype == 3):
                        tag = "SD/USB" if dtype == 2 else messages.t("fixed")
                        drives.append((letter, f"[{tag}] {letter}"))
        except Exception:
            pass

    return drives


@dataclass
class GameEntry:
    cue_path: Path
    rel_path: str
    folder_name: str
    game_id: str
    has_cue_cov: bool
    has_folder_cov: bool
    has_cht: bool
    has_lsd: bool


def list_sd_games(sd_root: Path) -> List[GameEntry]:
    """Lists all .cue games on the SD card (excluding UPDATE, PicoPlayer, and Dumps)."""
    games: List[GameEntry] = []
    skip_dirs = {"update", "picoplayer", "dumps", "system volume information", "$recycle.bin"}
    for dirpath, dirnames, filenames in os.walk(sd_root):
        rel = Path(dirpath).relative_to(sd_root)
        if str(rel) == ".":
            dirnames[:] = sorted(d for d in dirnames if d.lower() not in skip_dirs and not d.startswith("."))
        else:
            dirnames[:] = sorted(d for d in dirnames if not d.startswith("."))
        for fn in sorted(filenames):
            if fn.lower().endswith(".cue") and not fn.startswith("."):
                cue = Path(dirpath) / fn
                gid = extract_game_id_from_cue(cue) or "—"
                cue_cov = cue.with_suffix(".cov").is_file()
                folder_cov = (cue.parent != sd_root and (cue.parent.parent / f"{cue.parent.name}.cov").is_file())
                games.append(GameEntry(
                    cue_path=cue,
                    rel_path=str(cue.relative_to(sd_root)),
                    folder_name=cue.parent.name if cue.parent != sd_root else "",
                    game_id=gid,
                    has_cue_cov=cue_cov,
                    has_folder_cov=folder_cov,
                    has_cht=cue.with_suffix(".cht").is_file(),
                    has_lsd=cue.with_suffix(".lsd").is_file() or cue.with_suffix(".sbi").is_file(),
                ))
    return games


def detect_default_db_dir() -> Optional[Path]:
    candidates: List[Path] = []
    if getattr(sys, "frozen", False):
        exe_dir = Path(sys.executable).resolve().parent
        candidates.append(exe_dir)
        candidates.append(exe_dir / "db")
    candidates.extend([
        Path.cwd(),
        Path.cwd() / "cloned_files" / "PicoStation_SD_Manager_07",
        Path.cwd() / "cloned_files" / "PicoStation.SD.manager",
        Path(__file__).resolve().parent,
        Path(__file__).resolve().parent.parent / "cloned_files" / "PicoStation_SD_Manager_07",
    ])
    for c in candidates:
        if (c / "covers").is_dir():
            return c
    return None


_BUNDLED_CHEATS_CACHE: Optional[Dict[str, bytes]] = None


def _get_bundled_cheats_zip() -> Optional[Path]:
    candidates: List[Path] = []
    meipass = getattr(sys, "_MEIPASS", None)
    if meipass:
        candidates.append(Path(meipass) / "assets" / "cheats_db.zip")
    candidates.append(Path(__file__).resolve().parent / "assets" / "cheats_db.zip")
    if getattr(sys, "frozen", False):
        candidates.append(Path(sys.executable).resolve().parent / "assets" / "cheats_db.zip")
    for p in candidates:
        if p.is_file():
            return p
    return None


def find_bundled_redump_dat() -> Optional[Path]:
    """Localiza o DAT Redump PS1 oficial embutido (assets/redump_psx_dat.zip)."""
    candidates: List[Path] = []
    meipass = getattr(sys, "_MEIPASS", None)
    if meipass:
        candidates.append(Path(meipass) / "assets" / "redump_psx_dat.zip")
    candidates.append(Path(__file__).resolve().parent / "assets" / "redump_psx_dat.zip")
    if getattr(sys, "frozen", False):
        exe_dir = Path(sys.executable).resolve().parent
        candidates.append(exe_dir / "picostation_files" / "assets" / "redump_psx_dat.zip")
        candidates.append(exe_dir / "assets" / "redump_psx_dat.zip")
    for p in candidates:
        try:
            if p.is_file():
                return p
        except OSError:
            continue
    return None


def get_bundled_cheat_text(game_id: str) -> Optional[str]:
    """Read PicoMenu-ready .cht text for game_id from bundled DuckStation chtdb zip."""
    global _BUNDLED_CHEATS_CACHE
    if _BUNDLED_CHEATS_CACHE is None:
        zpath = _get_bundled_cheats_zip()
        cache: Dict[str, bytes] = {}
        if zpath is not None:
            try:
                with zipfile.ZipFile(zpath, "r") as zf:
                    for name in zf.namelist():
                        if name.lower().endswith(".cht"):
                            cache[Path(name).stem.upper()] = zf.read(name)
            except Exception:
                cache = {}
        _BUNDLED_CHEATS_CACHE = cache

    if not _BUNDLED_CHEATS_CACHE or not game_id:
        return None
    keys = [game_id.upper()]
    if "-" in game_id and len(game_id) == 10:
        p, d = game_id.split("-", 1)
        if len(d) == 5:
            keys.append(f"{p.upper()}_{d[:3]}.{d[3:]}")
    elif "_" in game_id and "." in game_id and len(game_id) == 11:
        p, rest = game_id.split("_", 1)
        d = rest.replace(".", "")
        if len(d) == 5:
            keys.append(f"{p.upper()}-{d}")
    for k in keys:
        data = _BUNDLED_CHEATS_CACHE.get(k)
        if data:
            return data.decode("latin-1", errors="replace")
    return None


def _find_db_file(folder: Optional[Path], game_id: str, ext: str) -> Optional[Path]:
    """Finds <GAMEID>.<ext> supporting both SLUS-01279 and SLUS_012.79 naming (case-insensitive)."""
    if folder is None or not folder.is_dir():
        return None
    # Build both canonical formats: SLUS-01279 and SLUS_012.79
    candidates = [f"{game_id}{ext}", f"{game_id}{ext.upper()}"]
    if "-" in game_id and len(game_id) == 10:
        prefix, digits = game_id.split("-", 1)
        if len(digits) == 5:
            alt_id = f"{prefix}_{digits[:3]}.{digits[3:]}"
            candidates.extend([f"{alt_id}{ext}", f"{alt_id}{ext.upper()}"])
    for name in candidates:
        p = folder / name
        if p.is_file():
            return p
    return None


def scan_and_populate_sd(
    sd_root: Path,
    db_root: Optional[Path] = None,
    cover_style: str = "default",
    folder_cover_style: Optional[str] = "default",
    apply_folder_covers: bool = True,
    copy_cheats: bool = True,
    copy_lsd: bool = True,
    overwrite: bool = False,
    log: Callable[[str], None] = print,
    progress: Optional[Callable[[int, int], None]] = None,
) -> ScanStats:
    stats = ScanStats()
    cue_files: List[Path] = []
    skip_dirs = {"update", "picoplayer", "dumps", "system volume information", "$recycle.bin"}

    for dirpath, dirnames, filenames in os.walk(sd_root):
        rel = Path(dirpath).relative_to(sd_root)
        if str(rel) == ".":
            dirnames[:] = [d for d in dirnames if d.lower() not in skip_dirs and not d.startswith(".")]
        else:
            dirnames[:] = [d for d in dirnames if not d.startswith(".")]
        for fn in sorted(filenames):
            if fn.lower().endswith(".cue") and not fn.startswith("."):
                cue_files.append(Path(dirpath) / fn)

    stats.cues_found = len(cue_files)
    total = max(1, len(cue_files))
    log(messages.t("cue_count").format(len(cue_files)))

    has_covers_db = bool(db_root and (db_root / "covers").is_dir())
    cover_dir = (db_root / "covers" / cover_style) if db_root else None
    alt_cover_dir = (db_root / "covers" / "default") if db_root else None
    folder_cov_dir = (db_root / "covers" / (folder_cover_style or cover_style)) if db_root else None
    cht_dir = (db_root / "cht") if db_root else None
    lsd_dir = (db_root / "lsd") if db_root else None
    sbi_dir = (db_root / "sbi") if db_root else None
    done_folders: set[Path] = set()

    for idx, cue in enumerate(cue_files):
        if progress:
            progress(idx + 1, total)

        game_id = extract_game_id_from_cue(cue)
        if not game_id:
            log(messages.t("no_id").format(cue.relative_to(sd_root)))
            continue

        # 1) Cover for .cue (Disc image — strictly from /covers)
        src_cov = _find_db_file(cover_dir, game_id, ".cov") or _find_db_file(alt_cover_dir, game_id, ".cov")
        if has_covers_db:
            dst_cov = cue.with_suffix(".cov")
            if src_cov is not None:
                if overwrite or not dst_cov.is_file():
                    try:
                        shutil.copy2(src_cov, dst_cov)
                        stats.covers_copied += 1
                        log(messages.t("disc_log").format(game_id, dst_cov.relative_to(sd_root)))
                    except OSError as e:
                        stats.errors += 1
                        log(messages.t("disc_err").format(dst_cov.name, e))
            else:
                stats.missing_covers += 1
                log(messages.t("missing_cov").format(game_id, cue.name))

        # 2) Cover for parent game folder (Box/Cover image — strictly from /covers)
        if has_covers_db and apply_folder_covers and cue.parent != sd_root and cue.parent not in done_folders:
            done_folders.add(cue.parent)
            f_src = _find_db_file(folder_cov_dir, game_id, ".cov") or src_cov
            f_dst = cue.parent.parent / f"{cue.parent.name}.cov"
            if f_src is not None and (overwrite or not f_dst.is_file()):
                try:
                    shutil.copy2(f_src, f_dst)
                    stats.folder_covers_copied += 1
                    log(messages.t("cover_log").format(game_id, f_dst.relative_to(sd_root)))
                except OSError as e:
                    stats.errors += 1
                    log(messages.t("cover_err").format(f_dst.name, e))

        # 3) Cheat (.cht — external db /cht first, else bundled DuckStation chtdb)
        if copy_cheats:
            dst_cht = cue.with_suffix(".cht")
            if overwrite or not dst_cht.is_file():
                src_cht = _find_db_file(cht_dir, game_id, ".cht")
                if src_cht is not None:
                    try:
                        shutil.copy2(src_cht, dst_cht)
                        stats.cheats_copied += 1
                        log(f"[CHEAT] {game_id} -> {dst_cht.relative_to(sd_root)}")
                    except OSError as e:
                        stats.errors += 1
                        log(messages.t("cheat_err").format(dst_cht.name, e))
                else:
                    bundled_cht = get_bundled_cheat_text(game_id)
                    if bundled_cht:
                        try:
                            dst_cht.write_text(bundled_cht, encoding="latin-1", newline="\n")
                            stats.cheats_copied += 1
                            log(f"[CHEAT] {game_id} (chtdb) -> {dst_cht.relative_to(sd_root)}")
                        except OSError as e:
                            stats.errors += 1
                            log(messages.t("cheat_err").format(dst_cht.name, e))

        # 4) LibCrypt (.lsd in /lsd or .sbi in /sbi — NEVER from /covers)
        if copy_lsd and db_root is not None:
            src_lsd = _find_db_file(lsd_dir, game_id, ".lsd")
            src_sbi = _find_db_file(sbi_dir, game_id, ".sbi") if src_lsd is None else None
            if src_lsd is not None:
                dst_lsd = cue.with_suffix(".lsd")
                if overwrite or not dst_lsd.is_file():
                    try:
                        shutil.copy2(src_lsd, dst_lsd)
                        stats.lsds_copied += 1
                        log(f"[LSD] {game_id} -> {dst_lsd.relative_to(sd_root)}")
                    except OSError as e:
                        stats.errors += 1
                        log(messages.t("lsd_err").format(dst_lsd.name, e))
            elif src_sbi is not None:
                dst_sbi = cue.with_suffix(".sbi")
                if overwrite or not dst_sbi.is_file():
                    try:
                        shutil.copy2(src_sbi, dst_sbi)
                        stats.lsds_copied += 1
                        log(f"[SBI] {game_id} -> {dst_sbi.relative_to(sd_root)}")
                    except OSError as e:
                        stats.errors += 1
                        log(messages.t("sbi_err").format(dst_sbi.name, e))

    return stats


# ---------------------------------------------------------------------------
# Forensics Add-in: Verificador de Imagens PS1 (Hash Redump / Integridade)
# ---------------------------------------------------------------------------

PS1_IMAGE_EXTS = {".cue", ".bin", ".img", ".iso", ".chd"}
RAW_SECTOR_BYTES = 2352
ISO_SECTOR_BYTES = 2048

IMG_STATUS_REDUMP_OK = "Redump OK"
IMG_STATUS_HASH_MISMATCH = "Hash Divergente"
IMG_STATUS_STRUCT_OK = "Estrutura OK (sem .dat)"
IMG_STATUS_CORRUPT = "Corrompido / Truncado"
IMG_STATUS_NO_HASH = "Estrutura OK (sem hash Redump)"
IMG_STATUS_NOT_IN_DAT = "Estrutura OK (sem entrada no .dat)"


class ImageVerificationCancelled(Exception):
    """Levantada quando o usuário cancela a verificação de imagens."""


@dataclass
class RedumpRom:
    game: str
    name: str
    size: Optional[int]
    crc32: str
    md5: str
    sha1: str


@dataclass
class RedumpDat:
    path: Path
    header_name: str
    entries: List[RedumpRom]


@dataclass
class Ps1ImageResult:
    path: Path
    rel_path: str
    kind: str
    size_bytes: int
    status: str
    structure_ok: bool
    crc32: str = ""
    md5: str = ""
    sha1: str = ""
    details: str = ""
    hashed: bool = False


def _norm_dat_hash(value: str, width: int) -> str:
    s = (value or "").strip().lower()
    if s.startswith("0x"):
        s = s[2:]
    if not s or len(s) > width:
        return ""
    if any(ch not in "0123456789abcdef" for ch in s):
        return ""
    return s.zfill(width)


def parse_redump_dat(dat_path: Path) -> RedumpDat:
    """Carrega um .dat XML do Redump (arquivo .dat/.xml ou .zip com o .dat dentro)."""
    dat_path = Path(dat_path)
    try:
        if dat_path.suffix.lower() == ".zip":
            with zipfile.ZipFile(dat_path, "r") as zf:
                member = next(
                    (n for n in zf.namelist() if n.lower().endswith(".dat") and not n.endswith("/")),
                    None,
                )
                if member is None:
                    raise ValueError(messages.t("dat_zip"))
                root = ET.fromstring(zf.read(member))
        else:
            tree = ET.parse(str(dat_path))
            root = tree.getroot()
    except (ET.ParseError, OSError, zipfile.BadZipFile, KeyError) as e:
        raise ValueError(messages.t("dat_err").format(e)) from e
    except ValueError as e:
        raise ValueError(messages.t("dat_err").format(e)) from e
    header_name = ""
    hdr = root.find("header")
    if hdr is not None:
        for tag in ("name", "description"):
            el = hdr.find(tag)
            if el is not None and el.text and el.text.strip():
                header_name = el.text.strip()
                break
    entries: List[RedumpRom] = []
    for parent in root.iter():
        ptag = parent.tag.split("}")[-1].lower()
        if ptag not in ("game", "machine", "software"):
            continue
        game_name = (parent.attrib.get("name") or "").strip()
        desc = parent.find("description")
        if desc is not None and desc.text and desc.text.strip():
            game_name = desc.text.strip()
        for rom in parent.iter():
            rtag = rom.tag.split("}")[-1].lower()
            if rtag not in ("rom", "disk"):
                continue
            attrs = {k.lower(): (v or "").strip() for k, v in rom.attrib.items()}
            name = attrs.get("name", "")
            if not name:
                continue
            size_val: Optional[int] = None
            if attrs.get("size"):
                try:
                    size_val = int(attrs["size"])
                except ValueError:
                    size_val = None
            entries.append(RedumpRom(
                game=game_name,
                name=name,
                size=size_val,
                crc32=_norm_dat_hash(attrs.get("crc", ""), 8),
                md5=_norm_dat_hash(attrs.get("md5", ""), 32),
                sha1=_norm_dat_hash(attrs.get("sha1", ""), 40),
            ))
    return RedumpDat(path=dat_path, header_name=header_name or dat_path.name, entries=entries)


def scan_ps1_images(root: Path) -> List[Path]:
    """Lista .cue/.bin/.img/.iso/.chd sob a raiz do SD (ignora ocultos/UPDATE/PicoPlayer/Dumps)."""
    root = Path(root)
    found: List[Path] = []
    skip_dirs = {"update", "picoplayer", "dumps", "system volume information", "$recycle.bin"}
    for dirpath, dirnames, filenames in os.walk(root):
        rel = Path(dirpath).relative_to(root)
        if str(rel) == ".":
            dirnames[:] = sorted(d for d in dirnames if d.lower() not in skip_dirs and not d.startswith("."))
        else:
            dirnames[:] = sorted(d for d in dirnames if not d.startswith("."))
        for fn in sorted(filenames):
            if fn.startswith("."):
                continue
            if Path(fn).suffix.lower() in PS1_IMAGE_EXTS:
                found.append(Path(dirpath) / fn)
    found.sort(key=lambda p: str(p.relative_to(root)).lower())
    return found


def _resolve_cue_reference(cue_dir: Path, fname: str) -> Optional[Path]:
    cand = cue_dir / fname
    if cand.is_file():
        return cand
    base = Path(fname).name.lower()
    try:
        for child in cue_dir.iterdir():
            if child.is_file() and child.name.lower() == base:
                return child
    except OSError:
        pass
    return None


def _parse_cue_references(cue_path: Path) -> Tuple[List[str], int]:
    try:
        text = cue_path.read_text(encoding="utf-8", errors="ignore")
    except OSError:
        return [], 0
    refs: List[str] = []
    for line in text.splitlines():
        m = _CUE_FILE_RE.search(line)
        if m:
            fname = (m.group(1) or m.group(2) or "").strip()
            if fname and fname not in refs:
                refs.append(fname)
    tracks = sum(1 for line in text.splitlines() if re.match(r"^\s*TRACK\s+\d+\s+\w+", line, re.IGNORECASE))
    return refs, tracks


def _validate_cue(cue_path: Path) -> Tuple[List[str], str]:
    issues: List[str] = []
    refs, tracks = _parse_cue_references(cue_path)
    if not refs:
        issues.append(messages.t("no_file"))
    if tracks <= 0:
        issues.append(messages.t("no_track"))
    resolved_ok = 0
    for ref in refs:
        target = _resolve_cue_reference(cue_path.parent, ref)
        if target is None:
            issues.append(messages.t("missing_ref").format(ref))
            continue
        resolved_ok += 1
        suffix = target.suffix.lower()
        sector = ISO_SECTOR_BYTES if suffix == ".iso" else RAW_SECTOR_BYTES
        try:
            size = target.stat().st_size
        except OSError as e:
            issues.append(messages.t("size_err").format(target.name, e))
            continue
        if size <= 0:
            issues.append(messages.t("empty_ref").format(target.name))
        elif size % sector != 0:
            issues.append(
                messages.t("size_bad").format(target.name, size, sector, size % sector)
            )
    detail = messages.t("refs_ok").format(resolved_ok) if not issues else "; ".join(issues)
    return issues, detail


def _validate_chd(path: Path) -> Tuple[List[str], str]:
    issues: List[str] = []
    try:
        size = path.stat().st_size
        with path.open("rb") as fp:
            hdr = fp.read(16)
    except OSError as e:
        return [messages.t("read_err").format(e)], messages.t("read_err").format(e)
    if len(hdr) < 16 or hdr[:8] != b"MComprHD":
        issues.append(messages.t("chd_magic"))
    else:
        header_len = struct.unpack(">I", hdr[8:12])[0]
        if header_len < 124 or header_len > size:
            issues.append(messages.t("chd_size").format(header_len, size))
    detail = messages.t("chd_ok") if not issues else "; ".join(issues)
    return issues, detail


def _validate_raw_image(path: Path, sector: int) -> Tuple[List[str], str]:
    try:
        size = path.stat().st_size
    except OSError as e:
        return [messages.t("read_err").format(e)], messages.t("read_err").format(e)
    if size <= 0:
        return [messages.t("empty_file")], messages.t("empty_file")
    rem = size % sector
    if rem != 0:
        msg = messages.t("sector_err").format(size, sector, rem)
        return [msg], msg
    return [], messages.t("sector_ok").format(sector, size // sector)


def _hash_file_chunked(
    path: Path,
    progress_cb: Optional[Callable[[int, int, str], None]] = None,
    cancel_cb: Optional[Callable[[], bool]] = None,
    chunk_size: int = 4 * 1024 * 1024,
) -> Tuple[str, str, str]:
    md5 = hashlib.md5()
    sha1 = hashlib.sha1()
    crc = 0
    total = path.stat().st_size
    done = 0
    with path.open("rb") as fp:
        while True:
            if cancel_cb and cancel_cb():
                raise ImageVerificationCancelled()
            buf = fp.read(chunk_size)
            if not buf:
                break
            md5.update(buf)
            sha1.update(buf)
            crc = zlib.crc32(buf, crc)
            done += len(buf)
            if progress_cb:
                progress_cb(done, total, path.name)
    return f"{crc & 0xFFFFFFFF:08X}", md5.hexdigest().upper(), sha1.hexdigest().upper()


def _compare_hashes_with_dat(result: Ps1ImageResult, dat: RedumpDat) -> Tuple[str, str]:
    sha1_l = result.sha1.lower()
    md5_l = result.md5.lower()
    crc_l = result.crc32.lower()
    name_l = result.path.name.lower()

    def entry_matches(e: RedumpRom) -> Tuple[bool, List[str]]:
        mismatch: List[str] = []
        if e.size is not None and e.size != result.size_bytes:
            mismatch.append(messages.t("size_diff").format(result.size_bytes, e.size))
        if e.sha1 and sha1_l and e.sha1 != sha1_l:
            mismatch.append("SHA-1")
        if e.md5 and md5_l and e.md5 != md5_l:
            mismatch.append("MD5")
        if e.crc32 and crc_l and e.crc32 != crc_l:
            mismatch.append("CRC32")
        has_any = bool(e.sha1 or e.md5 or e.crc32)
        return (has_any and not mismatch), mismatch

    name_candidates = [e for e in dat.entries if e.name.lower() == name_l]
    candidates = name_candidates
    if not candidates:
        for e in dat.entries:
            if (e.sha1 and e.sha1 == sha1_l) or (e.md5 and e.md5 == md5_l) or (e.crc32 and e.crc32 == crc_l):
                return IMG_STATUS_REDUMP_OK, messages.t("match_hash").format(e.name, e.game)
        size_candidates = [e for e in dat.entries if e.size is not None and e.size == result.size_bytes]
        if not size_candidates:
            return IMG_STATUS_NOT_IN_DAT, messages.t("unknown_file").format(dat.path.name)
        candidates = size_candidates

    mismatch_details: List[str] = []
    for e in candidates:
        ok, mismatch = entry_matches(e)
        if ok:
            return IMG_STATUS_REDUMP_OK, messages.t("match_dat").format(e.name, e.game)
        if mismatch:
            mismatch_details.append(messages.t("mismatch").format(e.name, ', '.join(mismatch)))
        else:
            mismatch_details.append(messages.t("missing_hash").format(e.name))
    detail = mismatch_details[0] if mismatch_details else messages.t("mismatch_dat").format(dat.path.name)
    return IMG_STATUS_HASH_MISMATCH, detail


def verify_ps1_images(
    root: Path,
    dat_path: Optional[Path] = None,
    progress_cb: Optional[Callable[[int, int, str], None]] = None,
    log: Optional[Callable[[str], None]] = None,
    cancel_cb: Optional[Callable[[], bool]] = None,
    on_result: Optional[Callable[[Ps1ImageResult], None]] = None,
) -> Tuple[List[Ps1ImageResult], Optional[RedumpDat]]:
    """
    Escaneia imagens PS1 do SD e valida estrutura + hashes (CRC32/MD5/SHA-1).
    Se `dat_path` for informado, compara com o .dat XML do Redump.
    Pode ser cancelado via `cancel_cb` (levanta ImageVerificationCancelled).
    """
    root = Path(root)
    if not root.is_dir():
        raise ValueError(messages.t("bad_dir").format(root))

    def _log(msg: str) -> None:
        if log:
            log(msg)

    def _cancelled() -> bool:
        return bool(cancel_cb and cancel_cb())

    if _cancelled():
        raise ImageVerificationCancelled()

    dat: Optional[RedumpDat] = None
    if dat_path is not None:
        dat = parse_redump_dat(Path(dat_path))
        _log(messages.t("dat_loaded").format(dat.header_name, len(dat.entries)))

    files = scan_ps1_images(root)
    _log(messages.t("ps1_count").format(len(files), root))
    if not files:
        return [], dat

    total_bytes = 0
    for p in files:
        try:
            total_bytes += p.stat().st_size
        except OSError:
            pass
    total_bytes = max(1, total_bytes)
    done_before = 0
    results: List[Ps1ImageResult] = []

    for idx, path in enumerate(files, 1):
        if _cancelled():
            raise ImageVerificationCancelled()
        try:
            size = path.stat().st_size
        except OSError:
            size = 0
        rel = str(path.relative_to(root))
        kind = path.suffix.lower().lstrip(".")
        _log(f"[{idx}/{len(files)}] {rel} ({kind.upper()}, {size} bytes)")

        issues: List[str] = []
        detail = ""
        if kind == "cue":
            issues, detail = _validate_cue(path)
        elif kind == "chd":
            issues, detail = _validate_chd(path)
        elif kind == "iso":
            issues, detail = _validate_raw_image(path, ISO_SECTOR_BYTES)
        elif kind in ("bin", "img"):
            issues, detail = _validate_raw_image(path, RAW_SECTOR_BYTES)
        else:
            detail = messages.t("extension")

        structure_ok = not issues
        crc32 = md5 = sha1 = ""
        hashed = False
        if kind in ("bin", "iso", "img"):
            try:
                def _prog(done: int, fsize: int, _name: str) -> None:
                    if progress_cb:
                        progress_cb(done_before + min(done, fsize), total_bytes, rel)

                crc32, md5, sha1 = _hash_file_chunked(path, _prog, cancel_cb)
                hashed = True
            except ImageVerificationCancelled:
                raise
            except OSError as e:
                issues.append(messages.t("read_err").format(e))
                structure_ok = False

        if not structure_ok:
            status = IMG_STATUS_CORRUPT
            detail = "; ".join(issues) if issues else detail
        elif hashed:
            if dat is None:
                status = IMG_STATUS_STRUCT_OK
            else:
                status, dat_detail = _compare_hashes_with_dat(
                    Ps1ImageResult(
                        path=path, rel_path=rel, kind=kind, size_bytes=size,
                        status="", structure_ok=True,
                        crc32=crc32, md5=md5, sha1=sha1, hashed=True,
                    ),
                    dat,
                )
                detail = f"{detail}; {dat_detail}" if detail else dat_detail
        else:
            if dat is None:
                status = IMG_STATUS_STRUCT_OK
            else:
                status = IMG_STATUS_NO_HASH
                detail = messages.t("incomparable").format(detail, kind.upper())

        done_before += size
        if progress_cb:
            progress_cb(done_before, total_bytes, rel)

        res = Ps1ImageResult(
            path=path,
            rel_path=rel,
            kind=kind,
            size_bytes=size,
            status=status,
            structure_ok=structure_ok,
            crc32=crc32,
            md5=md5,
            sha1=sha1,
            details=detail,
            hashed=hashed,
        )
        results.append(res)
        if on_result:
            on_result(res)

    if _cancelled():
        raise ImageVerificationCancelled()
    return results, dat


def find_sd_forensic_binary() -> Optional[Path]:
    """Localiza o binário `sd-forensic` (bundle PyInstaller, app ao lado, repo, target/release|debug ou PATH)."""
    exe = "sd-forensic.exe" if sys.platform.startswith("win") else "sd-forensic"
    app_dir = get_app_dir()
    repo_root = Path(__file__).resolve().parent.parent
    candidates: List[Path] = [
        app_dir / exe,
        app_dir / "sd-forensic" / exe,
        app_dir / "sd-forensic" / "target" / "release" / exe,
        app_dir / "sd-forensic" / "target" / "debug" / exe,
        app_dir.parent / "sd-forensic" / "target" / "release" / exe,
        app_dir.parent / "sd-forensic" / "target" / "x86_64-pc-windows-gnu" / "release" / exe,
        app_dir.parent / "sd-forensic" / "target" / "debug" / exe,
        Path.cwd() / exe,
        Path.cwd() / "sd-forensic" / "target" / "release" / exe,
        repo_root / "sd-forensic" / "target" / "release" / exe,
        repo_root / "sd-forensic" / "target" / "x86_64-pc-windows-gnu" / "release" / exe,
        repo_root / "sd-forensic" / "target" / "debug" / exe,
    ]
    if getattr(sys, "frozen", False):
        exe_dir = Path(sys.executable).resolve().parent
        bundled: List[Path] = []
        meipass = getattr(sys, "_MEIPASS", None)
        if meipass:
            bundled.append(Path(meipass) / exe)
        bundled.extend([
            exe_dir / "picostation_files" / exe,
            exe_dir / exe,
            exe_dir / "sd-forensic" / exe,
            exe_dir / "sd-forensic" / "target" / "release" / exe,
        ])
        candidates = bundled + candidates
    for cand in candidates:
        try:
            if cand.is_file():
                return cand
        except OSError:
            continue
    which = shutil.which("sd-forensic")
    return Path(which) if which else None


# ---------------------------------------------------------------------------
# config.ini Reader / Writer
# ---------------------------------------------------------------------------

def _clamp_cfg(cfg: MenuConfigData) -> MenuConfigData:
    """Mirror PicoMenu pm_config.c clamps so Python<->C round-trips are stable."""
    cfg.theme = cfg.theme if 0 <= int(cfg.theme) <= 3 else 0
    cfg.style = 1 if cfg.style else 0
    cfg.wallpaper = 1 if cfg.wallpaper else 0
    cfg.opt_overclock = 1 if cfg.opt_overclock else 0
    cfg.opt_edc = 1 if cfg.opt_edc else 0
    cfg.opt_bootsector = 1 if cfg.opt_bootsector else 0
    cfg.save_target = 1 if int(cfg.save_target) == 1 else 0
    if cfg.actopen not in (8, 12, 13, 14, 15):
        cfg.actopen = 14
    if cfg.actback not in (8, 12, 13, 14, 15):
        cfg.actback = 13
    if not any(cfg.lang == code for code, _ in LANGUAGES):
        cfg.lang = 8
    if cfg.screensaver != 0:
        cfg.screensaver = max(10, min(3600, int(cfg.screensaver)))
    cfg.autostart = int(cfg.autostart) if int(cfg.autostart) in (0, 3, 5, 10) else 0
    cfg.ppskin = 1 if int(getattr(cfg, "ppskin", 0)) == 1 else 0
    s = int(getattr(cfg, "snow", 1))
    cfg.snow = 0 if s < 0 else (2 if s > 2 else s)
    cfg.latest = str(getattr(cfg, "latest", "") or "").strip()[:15]
    return cfg


def apply_release_season_default(cfg: MenuConfigData) -> bool:
    """Mirror PicoMenu pmSettingsApplyReleaseSeasonDefault().

    Promotes snow to SEASON_RELEASE_DEFAULT only when latest != SEASON_RELEASE_TAG.
    """
    _clamp_cfg(cfg)
    if cfg.latest == SEASON_RELEASE_TAG:
        return False
    cfg.snow = SEASON_RELEASE_DEFAULT
    cfg.latest = SEASON_RELEASE_TAG
    return True


def load_config_ini(sd_root: Path) -> MenuConfigData:
    cfg = MenuConfigData()
    path = sd_root / "config.ini"
    if not path.is_file():
        return cfg
    try:
        for line in path.read_text(encoding="utf-8", errors="ignore").splitlines():
            line = line.strip()
            if not line or line.startswith("#") or line.startswith(";") or "=" not in line:
                continue
            k, v = [p.strip() for p in line.split("=", 1)]
            kl = k.lower()
            if kl in ("background", "frame", "filelist", "cursor", "text"):
                hv = v.lstrip("#").upper()
                if len(hv) == 6 and all(c in "0123456789ABCDEF" for c in hv):
                    setattr(cfg, kl, hv)
            elif kl in ("style", "wallpaper", "actopen", "actback", "lang", "screensaver",
                        "theme", "opt_overclock", "opt_edc", "opt_bootsector", "save_target",
                        "autostart", "ppskin", "snow", "rev", "crc32"):
                try:
                    val = int(v, 0) if not (len(v) > 1 and v[0] == "0" and v[1].isdigit()) else int(v, 10)
                    if kl == "screensaver":
                        if val < 0:
                            continue  # Reject negative values (matches firmware pm_config.c)
                        val = 0 if val == 0 else max(10, min(3600, val))
                    setattr(cfg, kl, val)
                except ValueError:
                    pass
            elif kl == "latest":
                lv = v.split("#", 1)[0].split(";", 1)[0].strip()
                if lv:
                    cfg.latest = lv[:15]
    except OSError:
        pass
    return _clamp_cfg(cfg)


def _cfg_canonical_body(cfg: MenuConfigData) -> str:
    """Canonical key=value body (stable order) used for CRC32 + sync.

    Matches PicoMenu pmCfgCanonicalBody ordering. rev/crc32 excluded."""
    return (
        f"background={cfg.background.upper()}\n"
        f"frame={cfg.frame.upper()}\n"
        f"filelist={cfg.filelist.upper()}\n"
        f"cursor={cfg.cursor.upper()}\n"
        f"text={cfg.text.upper()}\n"
        f"style={cfg.style}\n"
        f"wallpaper={cfg.wallpaper}\n"
        f"actopen={cfg.actopen}\n"
        f"actback={cfg.actback}\n"
        f"lang={cfg.lang}\n"
        f"screensaver={cfg.screensaver}\n"
        f"theme={cfg.theme}\n"
        f"opt_overclock={cfg.opt_overclock}\n"
        f"opt_edc={cfg.opt_edc}\n"
        f"opt_bootsector={cfg.opt_bootsector}\n"
        f"save_target={cfg.save_target}\n"
        f"autostart={cfg.autostart}\n"
        f"ppskin={cfg.ppskin}\n"
    )


def _cfg_crc32(cfg: MenuConfigData) -> int:
    import zlib
    return zlib.crc32(_cfg_canonical_body(cfg).encode("utf-8")) & 0xFFFFFFFF


def save_config_ini(sd_root: Path, cfg: MenuConfigData) -> Path:
    """Write canonical config.ini; increments monotonic `rev`; stores `crc32`.

    Backward compatible: PicoMenu/PicoStation ignore unknown keys; old keys preserved."""
    path = sd_root / "config.ini"
    try:
        on_disk = load_config_ini(sd_root)
        cfg.rev = max(int(cfg.rev), int(on_disk.rev)) + 1
        if not str(getattr(cfg, "latest", "") or "").strip() and on_disk.latest:
            cfg.latest = on_disk.latest
    except OSError:
        cfg.rev = int(cfg.rev) + 1
    _clamp_cfg(cfg)
    body = _cfg_canonical_body(cfg)
    crc = _cfg_crc32(cfg)
    cfg.crc32 = crc
    latest_line = f"latest={cfg.latest}\n" if cfg.latest else ""
    content = body + f"rev={cfg.rev}\n" + f"crc32=0x{crc:08X}\n" + f"snow={cfg.snow}\n" + latest_line
    # Atomic + LF-stable write (S4-A7): temp in same dir, fsync, replace.
    tmp = path.with_name(path.name + ".tmp")
    with open(tmp, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(content)
        fh.flush()
        os.fsync(fh.fileno())
    os.replace(tmp, path)
    return path


# ---------------------------------------------------------------------------
# PicoPlayer Audio Encoder (MP3/WAV) + Free Online ID3 Auto-Tagger
# ---------------------------------------------------------------------------

_TYPO_TRANS = str.maketrans({
    "\u2018": "'",   # ‘
    "\u2019": "'",   # ’
    "\u201A": "'",   # ‚
    "\u201B": "'",   # ‛
    "\u2032": "'",   # ′
    "\u201C": '"',   # “
    "\u201D": '"',   # ”
    "\u201E": '"',   # „
    "\u2033": '"',   # ″
    "\u2010": "-",   # ‐
    "\u2011": "-",   # ‑
    "\u2012": "-",   # ‒
    "\u2013": "-",   # –
    "\u2014": "-",   # —
    "\u2015": "-",   # ―
    "\u2212": "-",   # −
    "\u2026": "...", # …
    "\u00A0": " ",   # NBSP
})


def _sanitize_latin1(text: str) -> str:
    """Keeps clean Latin-1 characters supported by PicoPlayer's PU-20 font."""
    text = text.translate(_TYPO_TRANS).strip()
    out = []
    for ch in text:
        if 0x20 <= ord(ch) <= 0xFF:
            out.append(ch)
        else:
            norm = unicodedata.normalize("NFKD", ch).encode("latin-1", "ignore").decode("latin-1")
            out.append(norm)
    return "".join(out).strip()


def _sanitize_audio_stem(stem: str) -> str:
    """Produces a clean ASCII filename stem using only A-Z, a-z, 0-9 and '_' (accents/punctuation stay in ID3)."""
    s = stem.translate(_TYPO_TRANS)
    s = unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode("ascii")
    s = s.replace("'", "").replace('"', "")
    s = re.sub(r"[^A-Za-z0-9]+", "_", s)
    s = re.sub(r"_+", "_", s).strip("_")
    return s or "track"


def probe_audio_tags(src_path: Path) -> Dict[str, str]:
    tags = {"title": "", "artist": "", "album": ""}
    ffprobe_bin = find_ffprobe()
    if not ffprobe_bin:
        return tags
    try:
        res = subprocess.run(
            [ffprobe_bin, "-v", "quiet", "-print_format", "json", "-show_format", str(src_path)],
            capture_output=True, text=True, timeout=10, check=False, **_subprocess_kwargs(),
        )
        if res.returncode == 0 and res.stdout:
            data = json.loads(res.stdout)
            raw = data.get("format", {}).get("tags", {}) or {}
            low = {k.lower(): str(v) for k, v in raw.items()}
            tags["title"]  = _sanitize_latin1(low.get("title", ""))
            tags["artist"] = _sanitize_latin1(low.get("artist", ""))
            tags["album"]  = _sanitize_latin1(low.get("album", ""))
    except Exception:
        pass
    return tags


def lookup_online_id3(query_name: str) -> Dict[str, str]:
    """Free zero-key online ID3 metadata lookup via iTunes Search + MusicBrainz fallback."""
    # Clean track prefixes like "01 - ", "01. ", "[FLAC]", "(320kbps)"
    cleaned = re.sub(r"^\s*\d{1,3}[\s._-]+", "", query_name)
    cleaned = re.sub(r"[\[\(][^\]\)]*(kbps|flac|mp3|wav|ost|remaster|official)[^\]\)]*[\]\)]", "", cleaned, flags=re.I)
    cleaned = cleaned.replace("_", " ").strip()
    if len(cleaned) < 2:
        return {}

    # 1) iTunes Search API (free, no key, fast)
    try:
        url = "https://itunes.apple.com/search?" + urllib.parse.urlencode({
            "term": cleaned, "media": "music", "limit": 1
        })
        req = urllib.request.Request(url, headers={"User-Agent": "PicoManager/2.0"})
        with urllib.request.urlopen(req, timeout=5) as resp:
            data = json.loads(resp.read().decode("utf-8", errors="ignore"))
            results = data.get("results") or []
            if results:
                r0 = results[0]
                art_url = str(r0.get("artworkUrl100", "") or "")
                if art_url:
                    art_url = art_url.replace("100x100bb", "300x300bb")
                return {
                    "title":       _sanitize_latin1(r0.get("trackName", "")),
                    "artist":      _sanitize_latin1(r0.get("artistName", "")),
                    "album":       _sanitize_latin1(r0.get("collectionName", "")),
                    "artwork_url": art_url,
                }
    except Exception:
        pass

    # 2) MusicBrainz API fallback (open-source, free, no key)
    try:
        url = "https://musicbrainz.org/ws/2/recording/?" + urllib.parse.urlencode({
            "query": cleaned, "fmt": "json", "limit": 1
        })
        req = urllib.request.Request(url, headers={"User-Agent": "PicoManager/2.0 (https://github.com/Schickacka/PicoStation)"})
        with urllib.request.urlopen(req, timeout=6) as resp:
            data = json.loads(resp.read().decode("utf-8", errors="ignore"))
            recs = data.get("recordings") or []
            if recs:
                r0 = recs[0]
                artist = ""
                ac = r0.get("artist-credit") or []
                if ac and isinstance(ac[0], dict):
                    artist = ac[0].get("name", "")
                album = ""
                rels = r0.get("releases") or []
                if rels and isinstance(rels[0], dict):
                    album = rels[0].get("title", "")
                return {
                    "title":  _sanitize_latin1(r0.get("title", "")),
                    "artist": _sanitize_latin1(artist),
                    "album":  _sanitize_latin1(album),
                }
    except Exception:
        pass

    return {}


def _export_album_art_cov(
    src_file: Path,
    dst_cov: Path,
    artwork_url: str,
    auto_tag_online: bool,
    query_hint: str,
    log: Callable[[str], None],
) -> bool:
    """
    Generates <Track>.cov (128x128 8bpp PS1 format, 16,896 B) for PicoPlayer:
      1) First extracts embedded cover art from src_file via ffmpeg.
      2) Falls back to downloading official album art from iTunes when auto_tag_online is enabled.
    """
    if Image is None:
        log(messages.t("skip_art"))
        return False

    try:
        with tempfile.TemporaryDirectory(prefix="picomanager_art_") as tmpdir:
            tmp_dir = Path(tmpdir)
            emb_img = tmp_dir / "embedded.png"
            # 1) Try embedded art (APIC / attached_pic)
            ffmpeg_bin = find_ffmpeg()
            if ffmpeg_bin:
                res = subprocess.run(
                    [ffmpeg_bin, "-y", "-v", "error", "-i", str(src_file),
                     "-an", "-vframes", "1", str(emb_img)],
                    capture_output=True, text=True, timeout=10, check=False, **_subprocess_kwargs(),
                )
                if res.returncode == 0 and emb_img.is_file() and emb_img.stat().st_size > 0:
                    convert_image_to_cov(emb_img, dst_cov)
                    log(messages.t("art_embedded").format(dst_cov.name))
                    return True

            # 2) Fallback: online iTunes artwork (if enabled)
            if auto_tag_online:
                url = artwork_url
                if not url and query_hint:
                    found = lookup_online_id3(query_hint)
                    url = found.get("artwork_url", "")
                if url:
                    dl_img = tmp_dir / "online.jpg"
                    req = urllib.request.Request(url, headers={"User-Agent": "PicoManager/2.0"})
                    with urllib.request.urlopen(req, timeout=6) as resp:
                        dl_img.write_bytes(resp.read())
                    if dl_img.is_file() and dl_img.stat().st_size > 0:
                        convert_image_to_cov(dl_img, dst_cov)
                        log(messages.t("art_online").format(dst_cov.name))
                        return True
    except Exception as exc:
        log(messages.t("art_failed").format(src_file.name, exc))
    return False


_SOXR_CACHE: Tuple[Optional[str], Optional[bool]] = (None, None)


def _has_ffmpeg_soxr(ffmpeg_bin: Optional[str] = None) -> bool:
    """Returns True if the resolved ffmpeg binary supports libsoxr resampling."""
    global _SOXR_CACHE
    bin_path = ffmpeg_bin or find_ffmpeg()
    if not bin_path:
        return False
    if _SOXR_CACHE[0] != bin_path or _SOXR_CACHE[1] is None:
        try:
            res = subprocess.run(
                [bin_path, "-v", "quiet", "-buildconf"],
                capture_output=True, text=True, timeout=5, check=False, **_subprocess_kwargs(),
            )
            _SOXR_CACHE = (bin_path, "--enable-libsoxr" in (res.stdout or ""))
        except Exception:
            _SOXR_CACHE = (bin_path, False)
    return bool(_SOXR_CACHE[1])


def _probe_source_sample_rate(src_file: Path) -> Optional[int]:
    """Returns source audio sample rate in Hz via ffprobe, or None if unavailable."""
    ffprobe_bin = find_ffprobe()
    if not ffprobe_bin:
        return None
    try:
        res = subprocess.run(
            [ffprobe_bin, "-v", "quiet", "-select_streams", "a:0",
             "-show_entries", "stream=sample_rate", "-of", "csv=p=0", str(src_file)],
            capture_output=True, text=True, timeout=8, check=False, **_subprocess_kwargs(),
        )
        val = (res.stdout or "").strip().splitlines()
        if res.returncode == 0 and val:
            return int(val[0].strip())
    except Exception:
        pass
    return None


def convert_audio_for_picoplayer(
    src_file: Path,
    sd_root: Path,
    profile: str = "mp3_v0",
    auto_tag_online: bool = True,
    log: Callable[[str], None] = print,
    used_dests: Optional[set] = None,
) -> Path:
    """
    Converts a single audio file to PS1/RP2040-optimal format inside <SD>/PicoPlayer/.
    Also extracts embedded album art (or fetches online artwork) to <Track>.cov (128x128 8bpp).
    Profiles: 'mp3_v0' (default, LAME VBR -V 0 -q 0), 'mp3_320' (LAME 320k CBR -q 0), 'wav_cd'
    """
    ffmpeg_bin = find_ffmpeg()
    if not ffmpeg_bin:
        raise RuntimeError(
            messages.t("ff_path").format(get_app_dir() / 'ffmpeg', FFMPEG_DOWNLOAD_URL)
        )

    out_dir = sd_root / "PicoPlayer"
    out_dir.mkdir(parents=True, exist_ok=True)

    tags = probe_audio_tags(src_file)
    artwork_url = ""
    if auto_tag_online and (not tags["title"] or not tags["artist"]):
        found = lookup_online_id3(src_file.stem)
        if found:
            tags["title"]  = tags["title"]  or found.get("title", "")
            tags["artist"] = tags["artist"] or found.get("artist", "")
            tags["album"]  = tags["album"]  or found.get("album", "")
            artwork_url    = found.get("artwork_url", "")
            log(f"  [ID3] {tags['title']} — {tags['artist']} ({tags['album']})")

    if not tags["title"]:
        tags["title"] = _sanitize_latin1(src_file.stem)

    safe_stem = _sanitize_audio_stem(src_file.stem)
    is_wav = (profile == "wav_cd")
    ext = ".wav" if is_wav else ".mp3"
    cand_name = f"{safe_stem}{ext}"
    if used_dests is not None:
        if cand_name.lower() in used_dests:
            suffix = 2
            while f"{safe_stem}_{suffix}{ext}".lower() in used_dests:
                suffix += 1
            cand_name = f"{safe_stem}_{suffix}{ext}"
        used_dests.add(cand_name.lower())
    dst_file = out_dir / cand_name

    tmp_file = out_dir / f".{dst_file.name}.tmp"
    cmd = [ffmpeg_bin, "-y", "-v", "error", "-i", str(src_file), "-vn", "-ac", "2"]

    # Preserve bit-exact 44.1 kHz PCM when source is already 44.1 kHz; otherwise use SoXR (precision=28)
    src_sr = _probe_source_sample_rate(src_file)
    if src_sr != 44100:
        if _has_ffmpeg_soxr(ffmpeg_bin):
            cmd += ["-af", "aresample=44100:resampler=soxr:precision=28"]
        else:
            cmd += ["-ar", "44100"]

    if is_wav:
        cmd += ["-c:a", "pcm_s16le", "-f", "wav"]
    else:
        if profile == "mp3_v0":
            cmd += ["-c:a", "libmp3lame", "-q:a", "0", "-compression_level", "0", "-id3v2_version", "3"]
        else:
            cmd += ["-c:a", "libmp3lame", "-b:a", "320k", "-compression_level", "0", "-id3v2_version", "3"]
        if tags["title"]:
            cmd += ["-metadata", f"title={tags['title']}"]
        if tags["artist"]:
            cmd += ["-metadata", f"artist={tags['artist']}"]
        if tags["album"]:
            cmd += ["-metadata", f"album={tags['album']}"]
        cmd += ["-f", "mp3"]
    cmd.append(str(tmp_file))

    try:
        res = subprocess.run(cmd, capture_output=True, text=True, timeout=300, check=False, **_subprocess_kwargs())
    except subprocess.TimeoutExpired as exc:
        tmp_file.unlink(missing_ok=True)
        raise RuntimeError(messages.t("ff_timeout").format(src_file.name)) from exc

    if res.returncode != 0 or not tmp_file.is_file():
        tmp_file.unlink(missing_ok=True)
        raise RuntimeError(messages.t("ff_failed").format(src_file.name, res.stderr.strip()))

    tmp_file.replace(dst_file)

    # Export <Track>.cov (128x128 8bpp PS1 album art) alongside the audio file
    query_hint = f"{tags['artist']} {tags['title']}".strip() if tags["artist"] else src_file.stem
    _export_album_art_cov(src_file, dst_file.with_suffix(".cov"), artwork_url, auto_tag_online, query_hint, log)
    return dst_file


# ---------------------------------------------------------------------------
# PicoPlayer Precomputed TOC Cache (SD:/PicoPlayer/index.pp — "PPT1" v1)
# ---------------------------------------------------------------------------

_PP_MAX_TRACKS = 99
_PP_MAX_DISC_SECTORS = 449800  # ~99:57:00 (leaves headroom for 150-sector pregap in 2-digit BCD)
_PP_FMT_MP3 = 1
_PP_FMT_WAV = 2


def _fnv1a_file_sig(filename: str, fsize: int) -> int:
    """Must match fnv1aFileSig() in src/pico_audio.cpp byte-for-byte."""
    h = 2166136261
    for b in filename.encode("utf-8", errors="ignore"):
        if 65 <= b <= 90:  # ASCII A..Z -> a..z
            b += 32
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    h = ((h ^ 0xFF) * 16777619) & 0xFFFFFFFF
    sz = fsize & 0xFFFFFFFF
    for shift in (0, 8, 16, 24):
        h = ((h ^ ((sz >> shift) & 0xFF)) * 16777619) & 0xFFFFFFFF
    return h


def _pack_fixed_str(text: str, size: int) -> bytes:
    raw = _sanitize_latin1(text).encode("utf-8", errors="ignore")
    if len(raw) >= size:
        raw = raw[: size - 1]
        # Avoid cutting a multi-byte UTF-8 sequence in half
        while raw and (raw[-1] & 0xC0) == 0x80:
            raw = raw[:-1]
        if raw and (raw[-1] & 0x80):
            raw = raw[:-1]
    return raw + b"\x00" * (size - len(raw))


def _ffprobe_audio_info(path: Path) -> Tuple[Optional[float], Dict[str, str]]:
    """Returns (duration_seconds, {title, artist, album}) via ffprobe if available."""
    tags = {"title": "", "artist": "", "album": ""}
    dur: Optional[float] = None
    ffprobe_bin = find_ffprobe()
    if not ffprobe_bin:
        return dur, tags
    try:
        res = subprocess.run(
            [ffprobe_bin, "-v", "quiet", "-print_format", "json", "-show_format", str(path)],
            capture_output=True, text=True, timeout=10, check=False, **_subprocess_kwargs(),
        )
        if res.returncode == 0 and res.stdout:
            fmt = json.loads(res.stdout).get("format", {}) or {}
            if "duration" in fmt:
                try:
                    d = float(fmt["duration"])
                    if d > 0.0:
                        dur = d
                except ValueError:
                    pass
            raw = fmt.get("tags", {}) or {}
            low = {k.lower(): str(v) for k, v in raw.items()}
            tags["title"]  = _sanitize_latin1(low.get("title", ""))
            tags["artist"] = _sanitize_latin1(low.get("artist", ""))
            tags["album"]  = _sanitize_latin1(low.get("album", ""))
    except Exception:
        pass
    return dur, tags


def _probe_wav_for_index(path: Path) -> Optional[dict]:
    fsize = path.stat().st_size
    if fsize < 44:
        return None
    with path.open("rb") as f:
        hdr = f.read(12)
        if len(hdr) < 12 or hdr[:4] != b"RIFF" or hdr[8:12] != b"WAVE":
            return None
        got_fmt = got_data = False
        audio_fmt = channels = bits = 0
        sample_rate = data_off = data_bytes = 0
        while not (got_fmt and got_data):
            chdr = f.read(8)
            if len(chdr) < 8:
                break
            cid = chdr[:4]
            csize = struct.unpack("<I", chdr[4:8])[0]
            cpos = f.tell()
            if cid == b"fmt " and csize >= 16:
                fbuf = f.read(16)
                if len(fbuf) == 16:
                    audio_fmt, channels, sample_rate, _, _, bits = struct.unpack("<HHIIHH", fbuf)
                    got_fmt = True
            elif cid == b"data":
                data_off = cpos
                data_bytes = csize
                got_data = True
            f.seek(cpos + csize + (csize & 1))

    if not (got_fmt and got_data) or audio_fmt != 1 or bits != 16 or channels not in (1, 2) or sample_rate != 44100:
        return None
    if data_off >= fsize:
        return None
    data_bytes = min(data_bytes, fsize - data_off)
    if data_bytes < 2352:
        return None
    bytes_per_sec = 2352 if channels == 2 else 1176
    length_sectors = max(75, min(330000, (data_bytes + bytes_per_sec - 1) // bytes_per_sec))
    _, tags = _ffprobe_audio_info(path)
    return {
        "format": _PP_FMT_WAV,
        "channels": channels,
        "bitrate_kbps": (sample_rate * channels * 16) // 1000,
        "sample_rate_hz": sample_rate,
        "data_offset": data_off,
        "data_bytes": data_bytes,
        "length_sectors": length_sectors,
        "title": tags["title"] or _sanitize_latin1(path.stem),
        "artist": tags["artist"],
        "album": tags["album"] or "SD:/PICOPLAYER/",
    }


def _probe_mp3_for_index(path: Path) -> Optional[dict]:
    fsize = path.stat().st_size
    if fsize < 128:
        return None
    with path.open("rb") as f:
        hdr = f.read(10)
        data_off = 0
        if len(hdr) == 10 and hdr[:3] == b"ID3":
            tag_sz = ((hdr[6] & 0x7F) << 21) | ((hdr[7] & 0x7F) << 14) | ((hdr[8] & 0x7F) << 7) | (hdr[9] & 0x7F)
            data_off = 10 + tag_sz
            if data_off >= fsize:
                data_off = 0
        f.seek(data_off)
        scan = f.read(4096)

        # Check trailing ID3v1 "TAG"
        audio_end = fsize
        if fsize > data_off + 128:
            f.seek(fsize - 128)
            if f.read(3) == b"TAG":
                audio_end = fsize - 128

    br_m1 = (0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0)
    br_m2 = (0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0)
    sr_m1 = (44100, 48000, 32000, 0)
    sr_m2 = (22050, 24000, 16000, 0)
    sr_m25 = (11025, 12000, 8000, 0)

    sync = -1
    for i in range(len(scan) - 3):
        # Match Helix 12-bit syncword (MPEG-1 & MPEG-2 only; reject MPEG-2.5 vb==0)
        if scan[i] == 0xFF and (scan[i + 1] & 0xF0) == 0xF0:
            vb = (scan[i + 1] >> 3) & 0x03
            lb = (scan[i + 1] >> 1) & 0x03
            bi = (scan[i + 2] >> 4) & 0x0F
            si = (scan[i + 2] >> 2) & 0x03
            if vb >= 2 and lb == 1 and 0 < bi < 15 and si < 3:
                sync = i
                break
    if sync < 0:
        return None

    h0, h1, h2, h3 = scan[sync : sync + 4]
    vb = (h1 >> 3) & 0x03
    bi = (h2 >> 4) & 0x0F
    si = (h2 >> 2) & 0x03
    pad = (h2 >> 1) & 0x01
    ch_mode = (h3 >> 6) & 0x03

    kbps = br_m1[bi] if vb == 3 else br_m2[bi]
    sr = sr_m1[si] if vb == 3 else (sr_m2[si] if vb == 2 else sr_m25[si])
    if kbps <= 0 or sr <= 0:
        return None
    channels = 1 if ch_mode == 3 else 2
    samples_per_frame = 1152 if vb == 3 else 576
    first_frame_bytes = ((144 if vb == 3 else 72) * kbps * 1000) // sr + pad
    data_off += sync

    # Detect Xing / Info / VBRI header
    xing_frames = 0
    side_info = (17 if channels == 1 else 32) if vb == 3 else (9 if channels == 1 else 17)
    x_off = sync + 4 + side_info
    if x_off + 12 <= len(scan) and scan[x_off : x_off + 4] in (b"Xing", b"Info"):
        flags = struct.unpack(">I", scan[x_off + 4 : x_off + 8])[0]
        if flags & 0x01:
            xing_frames = struct.unpack(">I", scan[x_off + 8 : x_off + 12])[0]
        if first_frame_bytes >= 24 and data_off + first_frame_bytes < audio_end:
            data_off += first_frame_bytes
    elif sync + 36 + 18 <= len(scan) and scan[sync + 36 : sync + 40] == b"VBRI":
        xing_frames = struct.unpack(">I", scan[sync + 36 + 14 : sync + 36 + 18])[0]
        if first_frame_bytes >= 24 and data_off + first_frame_bytes < audio_end:
            data_off += first_frame_bytes

    audio_bytes = max(0, audio_end - data_off)
    if audio_bytes < 128:
        return None

    dur_sec, tags = _ffprobe_audio_info(path)
    if xing_frames > 0:
        length_sectors = (xing_frames * samples_per_frame * 75) // sr
        if length_sectors >= 75:
            kbps = max(8, (audio_bytes * 8 * 75) // (length_sectors * 1000))
    elif dur_sec is not None and dur_sec >= 1.0:
        length_sectors = int(round(dur_sec * 75.0))
        kbps = max(8, int((audio_bytes * 8) / (dur_sec * 1000.0)))
    else:
        length_sectors = (audio_bytes * 8 * 75) // (kbps * 1000)

    length_sectors = max(75, min(330000, length_sectors))
    return {
        "format": _PP_FMT_MP3,
        "channels": channels,
        "bitrate_kbps": min(65535, int(kbps)),
        "sample_rate_hz": sr,
        "data_offset": data_off,
        "data_bytes": audio_bytes,
        "length_sectors": length_sectors,
        "title": tags["title"] or _sanitize_latin1(path.stem),
        "artist": tags["artist"],
        "album": tags["album"] or "SD:/PICOPLAYER/",
    }


def build_picoplayer_index(
    sd_root: Path | str,
    log: Callable[[str], None] = print,
) -> Tuple[Path, int]:
    """
    Scans <SD>/PicoPlayer/ and writes <SD>/PicoPlayer/index.pp ("PPT1" v1) so
    the RP2040 loads the full PicoPlayer playlist in < 20 ms with exact durations
    and automatic FNV-1a directory change detection!
    """
    pp_dir = Path(sd_root) / "PicoPlayer"
    pp_dir.mkdir(parents=True, exist_ok=True)
    idx_path = pp_dir / "index.pp"

    dir_file_count = 0
    dir_hash_xor = 0
    dir_hash_sum = 0
    audio_files: List[Path] = []
    cov_sizes: Dict[str, int] = {}

    for entry in pp_dir.iterdir():
        if not entry.is_file() or entry.name.startswith("."):
            continue
        low = entry.name.lower()
        if low.endswith((".mp3", ".wav", ".cov")):
            sz = entry.stat().st_size
            sig = _fnv1a_file_sig(entry.name, sz)
            dir_hash_xor ^= sig
            dir_hash_sum = (dir_hash_sum + sig) & 0xFFFFFFFF
            dir_file_count += 1
            if low.endswith(".cov"):
                cov_sizes[low] = sz
            else:
                audio_files.append(entry)

    audio_files.sort(key=lambda p: p.name.lower())
    has_folder_art = cov_sizes.get("cover.cov", 0) >= 16896
    # Deduplicate identical .cov files into artGroup IDs (2..254) so PicoPlayer
    # transfers each unique album cover ONCE instead of once per track!
    import hashlib
    cov_hash_to_group: Dict[str, int] = {}
    next_art_group = 2

    packed_entries: List[bytes] = []
    cur_sector = 0

    for p in audio_files:
        if len(packed_entries) >= _PP_MAX_TRACKS:
            break
        fname_raw = p.name.encode("utf-8", errors="ignore")
        if len(fname_raw) >= 128:
            log(messages.t("long_name").format(p.name))
            continue
        info = _probe_wav_for_index(p) if p.suffix.lower() == ".wav" else _probe_mp3_for_index(p)
        if not info:
            continue
        if info["length_sectors"] > 328500:
            info["length_sectors"] = 328500
        has_art = 0
        cov_candidate = pp_dir / f"{p.stem}.cov"
        if not cov_candidate.is_file():
            # Case-insensitive lookup for <stem>.cov
            want_cov = f"{p.stem.lower()}.cov"
            if cov_sizes.get(want_cov, 0) >= 16896:
                for cand in pp_dir.iterdir():
                    if cand.name.lower() == want_cov:
                        cov_candidate = cand
                        break
        if cov_candidate.is_file() and cov_candidate.stat().st_size >= 16896:
            h = hashlib.sha256(cov_candidate.read_bytes()[:16896]).hexdigest()
            grp = cov_hash_to_group.get(h)
            if grp is None:
                grp = next_art_group if next_art_group < 254 else 1
                if next_art_group < 254:
                    cov_hash_to_group[h] = grp
                    next_art_group += 1
            has_art = grp
        elif has_folder_art:
            has_art = 254
        rec = struct.pack(
            "<128s36s28s28sBBBBHHIIII",
            fname_raw + b"\x00" * (128 - len(fname_raw)),
            _pack_fixed_str(info["title"], 36),
            _pack_fixed_str(info["artist"], 28),
            _pack_fixed_str(info["album"], 28),
            info["format"],
            info["channels"],
            has_art,
            0,
            info["bitrate_kbps"],
            info["sample_rate_hz"],
            info["data_offset"],
            info["data_bytes"],
            cur_sector,
            info["length_sectors"],
        )
        assert len(rec) == 244
        packed_entries.append(rec)
        cur_sector += info["length_sectors"]

    if not packed_entries:
        if idx_path.is_file():
            idx_path.unlink()
        log(messages.t("toc_empty"))
        return idx_path, 0

    header = struct.pack(
        "<4sHHHHII",
        b"PPT1",
        1,
        len(packed_entries),
        dir_file_count,
        0,
        dir_hash_xor,
        dir_hash_sum,
    )
    assert len(header) == 20
    tmp_path = pp_dir / ".index.pp.tmp"
    tmp_path.write_bytes(header + b"".join(packed_entries))
    tmp_path.replace(idx_path)

    total_min = cur_sector // (75 * 60)
    total_sec = (cur_sector // 75) % 60
    log(messages.t("toc_created").format(len(packed_entries), total_min, total_sec, idx_path.stat().st_size))
    return idx_path, len(packed_entries)
