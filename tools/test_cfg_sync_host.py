#!/usr/bin/env python3
"""Cross-language test: Canonical config.ini CRC32 + rev + keys, C <-> Python.

1. Python core.save_config_ini -> C pmValidateCfgCrc + CRC32 bit-identical + rev.
2. C emits canonical config.ini -> Python core.load_config_ini reads all keys.
3. Old config.ini (no rev/crc32/theme/save_target) backward compatible.
"""
import subprocess, sys, tempfile, os, zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "picomanager"))
import core  # noqa

CLI = os.environ.get("CFG_CRC_CLI", str(Path(tempfile.gettempdir()) / "opencode" / "cfg_crc_cli"))
fails = 0
def check(cond, msg):
    global fails
    print(("ok: " if cond else "FAIL: ") + msg)
    if not cond: fails += 1

def canonical_body(cfg):
    return core._cfg_canonical_body(cfg)

def cli(*args):
    return subprocess.run([CLI, *args], capture_output=True, text=True, check=True).stdout

def main():
    d = Path(tempfile.mkdtemp())

    # ---- 1. Python -> C ----
    cfg = core.MenuConfigData()
    core.save_config_ini(d, cfg)
    text = (d / "config.ini").read_text(encoding="utf-8")
    crc_py = zlib.crc32(canonical_body(cfg).encode()) & 0xFFFFFFFF
    rev_py = cfg.rev
    out = cli(str(d / "config.ini"))
    valid_c = int([l.split("=")[1] for l in out.splitlines() if l.startswith("CRCVALID=")][0])
    rev_c = int([l.split("=")[1] for l in out.splitlines() if l.startswith("rev=")][0])
    check(valid_c == 1, "C pmValidateCfgCrc == 1 (CRC32 identical bit-a-bit)")
    check(("crc32=0x%08X" % crc_py) in text, f"crc32 field == canonical crc32 0x{crc_py:08X}")
    check(rev_py == rev_c, f"rev match py={rev_py} c={rev_c}")
    check("crc32=0x%08X" % crc_py in text, "config.ini has crc32")
    check("rev=" in text and "theme=" in text and "save_target=" in text, "new keys present")

    # python reload own
    c2 = core.load_config_ini(d)
    check(c2.rev == rev_py and c2.crc32 == crc_py, "python reload rev+crc32")

    # ---- 2. C -> Python ----
    ct = Path(tempfile.mkdtemp()) / "config.ini"
    subprocess.run([CLI, "--emit", str(ct)], check=True)
    c3 = core.load_config_ini(ct.parent)
    check(c3.rev == 7, "C emit rev=7 read by python")
    check(c3.theme == 0 and c3.save_target == 1 and c3.opt_overclock == 1 and c3.autostart == 0 and c3.ppskin == 0, "C emit keys read by python")
    check(c3.style == 0 and c3.screensaver == 60 and c3.lang == 8, "C emit classic keys read by python")

    # ---- 3. old config.ini ----
    old = Path(tempfile.mkdtemp())
    (old / "config.ini").write_text(
        "background=080828\nframe=3141C5\nfilelist=222662\ncursor=4C5EF0\ntext=FFFFFF\n"
        "style=1\nwallpaper=0\nactopen=14\nactback=13\nlang=8\nscreensaver=30\n", encoding="utf-8")
    c4 = core.load_config_ini(old)
    check(c4.rev == 0 and c4.crc32 == 0, "old ini rev/crc32 defaults 0")
    check(c4.theme == 0 and c4.save_target == 0 and c4.opt_overclock == 1 and c4.opt_edc == 1 and c4.opt_bootsector == 1, "old ini new-key defaults")
    check(c4.style == 1 and c4.screensaver == 30, "old ini classic keys preserved")

    print("\n" + ("ALL PASS" if fails == 0 else "FAILURES") + f" (fails={fails})")
    return 1 if fails else 0

if __name__ == "__main__":
    sys.exit(main())
