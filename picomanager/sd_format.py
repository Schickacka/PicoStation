#!/usr/bin/env python3
"""Cross-platform SD Card formatter optimized for PicoStation (RP2040 SPI FatFS).

Layout applied:
  - Partition table : MBR (DOS)
  - Alignment       : 4 MiB boundary (sector 8192)
  - Filesystem      : exFAT (default) or FAT32 LBA (0x0C, works on 4 GB .. 2 TB+)
  - Cluster size    : 32 KB (< 128 GiB) or 64 KB (>= 128 GiB)
  - Volume label    : PICOSTATION (configurable up to 11 ASCII chars)

Elevation is requested ONLY on demand when the user triggers a format:
  - Windows : ShellExecuteW(..., "runas", ...) UAC prompt
  - Linux   : pkexec (PolicyKit)
  - macOS   : diskutil eraseDisk
"""

from __future__ import annotations

import json
import os
import plistlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Tuple


@dataclass
class RemovableDisk:
    device: str
    model: str
    size_bytes: int
    label: str = ""
    fstype: str = ""
    mountpoints: List[str] = field(default_factory=list)
    disk_number: int = -1

    @property
    def size_gb_str(self) -> str:
        gb = self.size_bytes / (1000 ** 3)
        gib = self.size_bytes / (1024 ** 3)
        return f"{gib:.1f} GiB ({gb:.0f} GB)" if self.size_bytes > 0 else "0 B"

    @property
    def display_name(self) -> str:
        parts = [self.device]
        if self.model:
            parts.append(self.model.strip())
        parts.append(self.size_gb_str)
        if self.label or self.fstype:
            tag = " ".join(x for x in (self.label, self.fstype.upper() if self.fstype else "") if x)
            parts.append(f"[{tag}]")
        return " — ".join(parts)


def recommend_cluster_kb(size_bytes: int) -> int:
    """Return optimal FAT32 cluster size in KB for PicoStation SPI FatFS."""
    return 64 if size_bytes >= (128 * (1024 ** 3)) else 32


def _sanitize_fat_label(label: str) -> str:
    cleaned = re.sub(r"[^A-Z0-9 _-]", "", label.upper().strip())
    return (cleaned or "PICOSTATION")[:11]


def _partition_device_path(disk_dev: str) -> str:
    if disk_dev[-1].isdigit():
        return f"{disk_dev}p1"
    return f"{disk_dev}1"


# ---------------------------------------------------------------------------
# Removable drive enumeration (strictly excludes OS / internal disks)
# ---------------------------------------------------------------------------

_SYSTEM_MOUNTS = {"/", "/boot", "/boot/efi", "/home", "/var", "/usr", "/etc", "/opt"}


def _collect_children_info(node: dict) -> Tuple[str, str, List[str]]:
    labels: List[str] = []
    fstypes: List[str] = []
    mounts: List[str] = []

    def walk(n: dict) -> None:
        if n.get("label"):
            labels.append(str(n["label"]))
        if n.get("fstype"):
            fstypes.append(str(n["fstype"]))
        mps = n.get("mountpoints")
        if isinstance(mps, list):
            for m in mps:
                if m:
                    mounts.append(str(m))
        elif n.get("mountpoint"):
            mounts.append(str(n["mountpoint"]))
        for ch in n.get("children") or []:
            walk(ch)

    walk(node)
    return (labels[0] if labels else "", fstypes[0] if fstypes else "", mounts)


def list_removable_sd_devices() -> List[RemovableDisk]:
    """Return ONLY removable USB/SD/MMC storage devices; never returns OS/internal disks."""
    if sys.platform.startswith("linux"):
        return _list_linux_disks()
    if sys.platform == "win32":
        return _list_windows_disks()
    if sys.platform == "darwin":
        return _list_macos_disks()
    return []


def _list_linux_disks() -> List[RemovableDisk]:
    cmd = ["lsblk", "-J", "-b", "-o", "NAME,PATH,SIZE,RM,HOTPLUG,TRAN,TYPE,MODEL,LABEL,FSTYPE,MOUNTPOINTS"]
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        cmd[-1] = "NAME,PATH,SIZE,RM,HOTPLUG,TRAN,TYPE,MODEL,LABEL,FSTYPE,MOUNTPOINT"
        proc = subprocess.run(cmd, capture_output=True, text=True)
        if proc.returncode != 0:
            return []

    data = json.loads(proc.stdout or "{}")
    disks: List[RemovableDisk] = []
    for dev in data.get("blockdevices") or []:
        if dev.get("type") != "disk":
            continue
        size_b = int(dev.get("size") or 0)
        if size_b <= 0:
            continue
        tran = str(dev.get("tran") or "").lower()
        rm = bool(dev.get("rm"))
        hotplug = bool(dev.get("hotplug"))
        if tran in ("nvme", "sata", "ata", "scsi") and not rm:
            continue
        if not (rm or hotplug or tran in ("usb", "mmc")):
            continue

        label, fstype, mounts = _collect_children_info(dev)
        if any(m in _SYSTEM_MOUNTS for m in mounts):
            continue

        path = str(dev.get("path") or f"/dev/{dev.get('name', '')}")
        model = str(dev.get("model") or "").strip()
        disks.append(RemovableDisk(
            device=path,
            model=model,
            size_bytes=size_b,
            label=label,
            fstype=fstype,
            mountpoints=mounts,
        ))
    return disks


def _list_windows_disks() -> List[RemovableDisk]:
    ps = (
        "$ErrorActionPreference='SilentlyContinue';"
        "Get-Disk | Where-Object { -not $_.IsSystem -and -not $_.IsBoot -and $_.Size -gt 0 "
        "-and ($_.BusType -eq 'USB' -or $_.BusType -eq 'SD' -or $_.BusType -eq 'MMC') } | "
        "ForEach-Object { "
        "$d=$_; $p=(Get-Partition -DiskNumber $d.Number | Where-Object {$_.DriveLetter} | Select-Object -First 1); "
        "$v=if($p){Get-Volume -DriveLetter $p.DriveLetter}else{$null}; "
        "[PSCustomObject]@{ Number=[int]$d.Number; Model=[string]$d.FriendlyName; "
        "Size=[int64]$d.Size; Letter=if($p){[string]$p.DriveLetter}else{''}; "
        "Label=if($v){[string]$v.FileSystemLabel}else{''}; "
        "FsType=if($v){[string]$v.FileSystem}else{''} } } | ConvertTo-Json -Compress"
    )
    proc = subprocess.run(
        ["powershell", "-NoProfile", "-NonInteractive", "-Command", ps],
        capture_output=True, text=True,
    )
    if proc.returncode != 0 or not proc.stdout.strip():
        return []
    raw = json.loads(proc.stdout)
    items = raw if isinstance(raw, list) else [raw]
    disks: List[RemovableDisk] = []
    for it in items:
        if not isinstance(it, dict):
            continue
        num = int(it.get("Number", -1))
        if num < 0:
            continue
        letter = str(it.get("Letter") or "").strip()
        mounts = [f"{letter}:\\"] if letter else []
        disks.append(RemovableDisk(
            device=f"\\\\.\\PhysicalDrive{num}",
            model=str(it.get("Model") or "").strip(),
            size_bytes=int(it.get("Size") or 0),
            label=str(it.get("Label") or "").strip(),
            fstype=str(it.get("FsType") or "").strip(),
            mountpoints=mounts,
            disk_number=num,
        ))
    return disks


def _list_macos_disks() -> List[RemovableDisk]:
    proc = subprocess.run(
        ["diskutil", "list", "-plist", "external", "physical"],
        capture_output=True,
    )
    if proc.returncode != 0 or not proc.stdout:
        return []
    plist = plistlib.loads(proc.stdout)
    disks: List[RemovableDisk] = []
    for entry in plist.get("AllDisksAndPartitions") or []:
        ident = str(entry.get("DeviceIdentifier") or "")
        size_b = int(entry.get("Size") or 0)
        if not ident or size_b <= 0:
            continue
        info_proc = subprocess.run(["diskutil", "info", "-plist", ident], capture_output=True)
        model = ""
        if info_proc.returncode == 0 and info_proc.stdout:
            info = plistlib.loads(info_proc.stdout)
            if info.get("Internal", False):
                continue
            model = str(info.get("MediaName") or info.get("IORegistryEntryName") or "").strip()
        parts = entry.get("Partitions") or []
        label = str(parts[0].get("VolumeName") or "") if parts else ""
        fstype = str(parts[0].get("Content") or "") if parts else ""
        mounts = [str(p.get("MountPoint")) for p in parts if p.get("MountPoint")]
        disks.append(RemovableDisk(
            device=f"/dev/{ident}",
            model=model,
            size_bytes=size_b,
            label=label,
            fstype=fstype,
            mountpoints=mounts,
        ))
    return disks


# ---------------------------------------------------------------------------
# FAT32 raw formatter math & on-disk structures (supports > 32 GB on Windows)
# ---------------------------------------------------------------------------

def build_fat32_structures(
    total_sectors: int,
    sectors_per_cluster: int,
    label: str = "PICOSTATION",
    hidden_sectors: int = 8192,
) -> Dict[str, object]:
    """Compute FAT32 BPB, FSInfo, FAT sector 0, and root directory sector."""
    bytes_per_sector = 512
    reserved_sectors = 32
    num_fats = 2
    root_cluster = 2
    fsinfo_sec = 1
    backup_boot_sec = 6

    if sectors_per_cluster <= 0 or (sectors_per_cluster & (sectors_per_cluster - 1)) != 0:
        raise ValueError(f"Invalid sectors_per_cluster={sectors_per_cluster}")
    if total_sectors <= reserved_sectors + 1024:
        raise ValueError(f"Volume too small for FAT32: {total_sectors} sectors")

    # Microsoft FAT32 FatSz32 formula, then exact cluster count check
    tmp1 = total_sectors - reserved_sectors
    tmp2 = (256 * sectors_per_cluster + num_fats) // 2
    fat_sz = (tmp1 + tmp2 - 1) // tmp2
    while True:
        data_sectors = total_sectors - reserved_sectors - (num_fats * fat_sz)
        cluster_count = data_sectors // sectors_per_cluster
        needed_fat_sectors = ((cluster_count + 2) * 4 + bytes_per_sector - 1) // bytes_per_sector
        if fat_sz >= needed_fat_sectors:
            break
        fat_sz += 1

    if cluster_count < 65525:
        raise ValueError(
            f"Cluster count {cluster_count} < 65525; decrease cluster size for FAT32"
        )

    vol_label = _sanitize_fat_label(label).ljust(11).encode("ascii")
    vol_id = int(time.time()) & 0xFFFFFFFF

    boot = bytearray(512)
    boot[0:3] = b"\xEB\x58\x90"
    boot[3:11] = b"MSDOS5.0"
    struct.pack_into("<HBHBHHBHHHIII", boot, 11,
                     bytes_per_sector,
                     sectors_per_cluster,
                     reserved_sectors,
                     num_fats,
                     0,                 # RootEntCnt (0 for FAT32)
                     0,                 # TotSec16
                     0xF8,              # Media (fixed/SD)
                     0,                 # FATSz16
                     63,                # SecPerTrk
                     255,               # NumHeads
                     hidden_sectors,    # HiddSec
                     total_sectors,     # TotSec32
                     fat_sz)            # FATSz32
    struct.pack_into("<HHIHH", boot, 40,
                     0,                 # ExtFlags
                     0,                 # FSVer
                     root_cluster,      # RootClus
                     fsinfo_sec,        # FSInfo
                     backup_boot_sec)   # BkBootSec
    # Fix exact BPB offsets 40..90 explicitly (above had wrong Reserved size)
    boot[52:64] = b"\x00" * 12
    boot[64] = 0x80                     # BS_DrvNum
    boot[65] = 0x00                     # BS_Reserved1
    boot[66] = 0x29                     # BS_BootSig
    struct.pack_into("<I", boot, 67, vol_id)
    boot[71:82] = vol_label
    boot[82:90] = b"FAT32   "
    boot[510:512] = b"\x55\xAA"

    free_clusters = max(0, cluster_count - 1)
    fsinfo = bytearray(512)
    struct.pack_into("<I", fsinfo, 0, 0x41615252)
    struct.pack_into("<III", fsinfo, 484, 0x61417272, free_clusters, 3)
    struct.pack_into("<I", fsinfo, 508, 0xAA550000)

    fat0 = bytearray(512)
    struct.pack_into("<III", fat0, 0, 0x0FFFFFF8, 0x0FFFFFFF, 0x0FFFFFFF)

    root = bytearray(512)
    root[0:11] = vol_label
    root[11] = 0x08  # ATTR_VOLUME_ID

    return {
        "bytes_per_sector": bytes_per_sector,
        "sectors_per_cluster": sectors_per_cluster,
        "reserved_sectors": reserved_sectors,
        "num_fats": num_fats,
        "fat_sz32": fat_sz,
        "cluster_count": cluster_count,
        "total_sectors": total_sectors,
        "boot_sector": bytes(boot),
        "fsinfo_sector": bytes(fsinfo),
        "fat_sector0": bytes(fat0),
        "root_dir_sector": bytes(root),
    }


# ---------------------------------------------------------------------------
# OS-specific formatting backends
# ---------------------------------------------------------------------------

def check_linux_exfat_support() -> Tuple[bool, str]:
    """Check if Linux exFAT formatting tools are installed; suggest install command if missing."""
    for tool in ("mkfs.exfat", "mkexfatfs"):
        found = shutil.which(tool)
        if found:
            return True, found

    if shutil.which("apt-get") or shutil.which("apt"):
        return False, "sudo apt install exfatprogs"
    if shutil.which("dnf"):
        return False, "sudo dnf install exfatprogs"
    if shutil.which("pacman"):
        return False, "sudo pacman -S exfatprogs"
    if shutil.which("zypper"):
        return False, "sudo zypper install exfatprogs"
    if shutil.which("apk"):
        return False, "sudo apk add exfatprogs"
    return False, "exfatprogs"


def format_sd_linux(
    device: str,
    label: str = "PICOSTATION",
    cluster_kb: Optional[int] = None,
    fs_type: str = "exfat",
) -> Tuple[bool, str]:
    disks = list_removable_sd_devices()
    target = next((d for d in disks if d.device == device), None)
    if target is None:
        return False, f"Dispositivo '{device}' não encontrado entre cartões removíveis seguros."

    fs = (fs_type or "exfat").strip().lower()
    if fs not in ("exfat", "fat32"):
        return False, f"Sistema de arquivos inválido: {fs_type}"

    for cmd_name in ("wipefs", "sfdisk", "pkexec"):
        if shutil.which(cmd_name) is None:
            return False, f"Ferramenta obrigatória ausente no sistema: {cmd_name}"

    if cluster_kb is None:
        cluster_kb = recommend_cluster_kb(target.size_bytes)
    spc = max(1, (cluster_kb * 1024) // 512)
    clean_label = _sanitize_fat_label(label)
    part_dev = _partition_device_path(target.device)

    if fs == "exfat":
        has_exfat, info_or_cmd = check_linux_exfat_support()
        if not has_exfat:
            return False, (
                "Ferramenta para exFAT não encontrada no Linux (pacote 'exfatprogs' ausente).\n\n"
                f"Instale executando:\n{info_or_cmd}\n\n"
                "Ou selecione FAT32 na lista de sistema de arquivos."
            )
        tool_name = Path(info_or_cmd).name
        if tool_name == "mkfs.exfat":
            mkfs_line = f'mkfs.exfat -c {cluster_kb}K -L "{clean_label}" "{part_dev}"'
        else:
            mkfs_line = f'mkexfatfs -s {spc} -n "{clean_label}" "{part_dev}"'
        sfdisk_rule = "8192,,07"
        fs_label = "exFAT"
    else:
        if shutil.which("mkfs.vfat") is None:
            return False, "Ferramenta obrigatória ausente no sistema: mkfs.vfat"
        mkfs_line = f'mkfs.vfat -F 32 -s {spc} -n "{clean_label}" "{part_dev}"'
        sfdisk_rule = "8192,,c,*"
        fs_label = "FAT32"

    # Best-effort user-space unmount before pkexec
    proc_list = subprocess.run(
        ["lsblk", "-nr", "-o", "PATH", target.device],
        capture_output=True, text=True,
    )
    for line in (proc_list.stdout or "").splitlines():
        p = line.strip()
        if p and p != target.device:
            subprocess.run(["udisksctl", "unmount", "-b", p], capture_output=True)

    script = (
        f'set -eu\n'
        f'for p in $(lsblk -nr -o PATH "{target.device}"); do\n'
        f'  if [ "$p" != "{target.device}" ] && findmnt -rn "$p" >/dev/null 2>&1; then\n'
        f'    umount "$p"\n'
        f'  fi\n'
        f'done\n'
        f'wipefs -a "{target.device}"\n'
        f'printf "label: dos\\nunit: sectors\\n{sfdisk_rule}\\n" | sfdisk --force "{target.device}"\n'
        f'partprobe "{target.device}" || blockdev --rereadpt "{target.device}"\n'
        f'sleep 1\n'
        f'{mkfs_line}\n'
        f'sync\n'
    )
    res = subprocess.run(["pkexec", "sh", "-c", script], capture_output=True, text=True)
    if res.returncode != 0:
        err = (res.stderr or res.stdout or "").strip()
        if "target is busy" in err or "ocupado" in err:
            return False, (
                "O cartão SD está em uso por outro aplicativo (feche janelas do gerenciador "
                "de arquivos ou terminais abertos nele e tente novamente)."
            )
        return False, err or f"pkexec retornou código {res.returncode}"

    # Remount nicely for immediate use
    time.sleep(1.0)
    subprocess.run(["udisksctl", "mount", "-b", part_dev], capture_output=True, text=True)
    return True, f"{part_dev} formatado em {fs_label} ({cluster_kb} KB/cluster, alinhamento 4 MiB)."


def format_sd_macos(
    device: str,
    label: str = "PICOSTATION",
    fs_type: str = "exfat",
) -> Tuple[bool, str]:
    disks = list_removable_sd_devices()
    target = next((d for d in disks if d.device == device), None)
    if target is None:
        return False, f"Device '{device}' is not a safe external disk."
    fs = (fs_type or "exfat").strip().lower()
    if fs not in ("exfat", "fat32"):
        return False, f"Unsupported filesystem: {fs_type}"
    clean_label = _sanitize_fat_label(label)
    mac_fs = "ExFAT" if fs == "exfat" else "FAT32"
    res = subprocess.run(
        ["diskutil", "eraseDisk", mac_fs, clean_label, "MBRFormat", target.device],
        capture_output=True, text=True,
    )
    if res.returncode != 0:
        return False, (res.stderr or res.stdout or "diskutil eraseDisk failed").strip()
    return True, (res.stdout or "Formatted cleanly.").strip()


def format_sd_windows_elevated(
    disk_number: int,
    label: str = "PICOSTATION",
    cluster_kb: Optional[int] = None,
    status_file: Optional[str] = None,
    fs_type: str = "exfat",
) -> int:
    """Executed inside elevated (UAC) process on Windows."""
    def finish(ok: bool, msg: str) -> int:
        if status_file:
            Path(status_file).write_text(("OK:" if ok else "ERROR:") + msg, encoding="utf-8")
        return 0 if ok else 1

    if sys.platform != "win32":
        return finish(False, "Windows-only backend.")

    fs = (fs_type or "exfat").strip().lower()
    if fs not in ("exfat", "fat32"):
        return finish(False, f"Sistema de arquivos inválido: {fs_type}")

    try:
        import ctypes
        from ctypes import wintypes

        # 1. Verify disk is removable/USB/SD and not OS disk
        disks = _list_windows_disks()
        target = next((d for d in disks if d.disk_number == disk_number), None)
        if target is None:
            return finish(False, f"Disco {disk_number} não é removível/seguro.")
        if cluster_kb is None:
            cluster_kb = recommend_cluster_kb(target.size_bytes)
        spc = max(1, (cluster_kb * 1024) // 512)
        clean_label = _sanitize_fat_label(label)

        # 2. Clean + MBR + 4 MiB alignment via diskpart
        if fs == "exfat":
            dp_script = (
                f"select disk {disk_number}\n"
                f"clean\n"
                f"convert mbr\n"
                f"create partition primary align=4096\n"
                f'format fs=exfat unit={cluster_kb}K label="{clean_label}" quick\n'
                f"assign\n"
                f"exit\n"
            )
        else:
            dp_script = (
                f"select disk {disk_number}\n"
                f"clean\n"
                f"convert mbr\n"
                f"create partition primary align=4096\n"
                f"assign\n"
                f"exit\n"
            )
        with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False, encoding="ascii") as tf:
            tf.write(dp_script)
            dp_path = tf.name
        try:
            dp_res = subprocess.run(["diskpart", "/s", dp_path], capture_output=True, text=True)
            if dp_res.returncode != 0:
                return finish(False, dp_res.stderr or dp_res.stdout or "diskpart failed")
        finally:
            try:
                os.unlink(dp_path)
            except OSError:
                pass

        # 3. Query assigned drive letter + exact sector count & offset
        ps = (
            f"$p = Get-Partition -DiskNumber {disk_number} -PartitionNumber 1; "
            f"[PSCustomObject]@{{ Letter=[string]$p.DriveLetter; "
            f"Bytes=[int64]$p.Size; Offset=[int64]$p.Offset }} | ConvertTo-Json -Compress"
        )
        pinfo = subprocess.run(["powershell", "-NoProfile", "-Command", ps], capture_output=True, text=True)
        if pinfo.returncode != 0 or not pinfo.stdout.strip():
            if fs == "exfat":
                return finish(True, f"Disco {disk_number} formatado em exFAT ({cluster_kb} KB/cluster, alinhamento 4 MiB).")
            return finish(False, "Falha ao ler partição recém-criada.")
        info = json.loads(pinfo.stdout)
        letter = str(info.get("Letter") or "").strip()
        if fs == "exfat":
            drv = f"{letter}:\\" if letter else f"Disco {disk_number}"
            return finish(True, f"{drv} formatado em exFAT ({cluster_kb} KB/cluster, alinhamento 4 MiB).")
        if not letter:
            return finish(False, "Nenhuma letra de unidade atribuída pelo Windows.")
        part_bytes = int(info["Bytes"])
        hidden_secs = int(info["Offset"]) // 512
        total_secs = part_bytes // 512

        structs = build_fat32_structures(total_secs, spc, label=clean_label, hidden_sectors=hidden_secs)
        fat_sz = int(structs["fat_sz32"])
        reserved = int(structs["reserved_sectors"])

        # 4. Open raw volume \\.\X:, lock + dismount, zero FAT/root area, write FAT32 structures
        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        GENERIC_READ_WRITE = 0xC0000000
        FILE_SHARE_RW = 0x00000003
        OPEN_EXISTING = 3
        FSCTL_LOCK_VOLUME = 0x00090018
        FSCTL_DISMOUNT_VOLUME = 0x00090020
        FSCTL_UNLOCK_VOLUME = 0x0009001C
        INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value

        vol_path = f"\\\\.\\{letter}:"
        h = kernel32.CreateFileW(vol_path, GENERIC_READ_WRITE, FILE_SHARE_RW, None, OPEN_EXISTING, 0, None)
        if h == INVALID_HANDLE_VALUE or h is None:
            return finish(False, f"CreateFileW({vol_path}) erro {ctypes.get_last_error()}")

        try:
            br = wintypes.DWORD(0)
            if not kernel32.DeviceIoControl(h, FSCTL_LOCK_VOLUME, None, 0, None, 0, ctypes.byref(br), None):
                return finish(False, "Não foi possível bloquear o volume (feche o Explorer nele).")
            kernel32.DeviceIoControl(h, FSCTL_DISMOUNT_VOLUME, None, 0, None, 0, ctypes.byref(br), None)

            def write_sector(sec_idx: int, data: bytes) -> None:
                off = ctypes.c_longlong(sec_idx * 512)
                if not kernel32.SetFilePointerEx(h, off, None, 0):
                    raise OSError(f"SetFilePointerEx({sec_idx}) err {ctypes.get_last_error()}")
                written = wintypes.DWORD(0)
                if not kernel32.WriteFile(h, data, len(data), ctypes.byref(written), None):
                    raise OSError(f"WriteFile({sec_idx}) err {ctypes.get_last_error()}")

            # Zero metadata region (reserved + 2*FAT + 1 root cluster)
            meta_secs = reserved + (2 * fat_sz) + spc
            zero_chunk = b"\x00" * (128 * 512)
            sec = 0
            while sec < meta_secs:
                n = min(128, meta_secs - sec)
                write_sector(sec, zero_chunk[: n * 512])
                sec += n

            write_sector(0, structs["boot_sector"])        # type: ignore[arg-type]
            write_sector(1, structs["fsinfo_sector"])      # type: ignore[arg-type]
            write_sector(6, structs["boot_sector"])        # type: ignore[arg-type]
            write_sector(7, structs["fsinfo_sector"])      # type: ignore[arg-type]
            write_sector(reserved, structs["fat_sector0"]) # type: ignore[arg-type]
            write_sector(reserved + fat_sz, structs["fat_sector0"])  # type: ignore[arg-type]
            write_sector(reserved + 2 * fat_sz, structs["root_dir_sector"])  # type: ignore[arg-type]

            kernel32.FlushFileBuffers(h)
            kernel32.DeviceIoControl(h, FSCTL_UNLOCK_VOLUME, None, 0, None, 0, ctypes.byref(br), None)
        finally:
            kernel32.CloseHandle(h)

        return finish(True, f"{letter}:\\ formatado em FAT32 ({cluster_kb} KB/cluster, alinhamento 4 MiB).")
    except Exception as exc:
        return finish(False, str(exc))


def launch_windows_uac_format(
    disk_number: int,
    label: str = "PICOSTATION",
    cluster_kb: Optional[int] = None,
    fs_type: str = "exfat",
) -> Tuple[bool, str]:
    import ctypes

    if cluster_kb is None:
        cluster_kb = 32
    fs = (fs_type or "exfat").strip().lower()
    if fs not in ("exfat", "fat32"):
        fs = "exfat"
    clean_label = _sanitize_fat_label(label)
    with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False) as tf:
        status_path = tf.name

    try:
        args: List[str] = []
        if not getattr(sys, "frozen", False):
            args.append(str(Path(__file__).resolve().parent / "app.py"))
        args.extend([
            "--format-sd-elevated",
            "--disk", str(disk_number),
            "--label", clean_label,
            "--cluster-kb", str(cluster_kb),
            "--fs", fs,
            "--status-file", status_path,
        ])
        params = subprocess.list2cmdline(args)
        rc = ctypes.windll.shell32.ShellExecuteW(None, "runas", sys.executable, params, None, 0)
        if rc <= 32:
            return False, "Elevação de administrador cancelada pelo usuário."

        deadline = time.time() + 180.0
        while time.time() < deadline:
            txt = Path(status_path).read_text(encoding="utf-8", errors="ignore").strip()
            if txt.startswith("OK:"):
                return True, txt[3:]
            if txt.startswith("ERROR:"):
                return False, txt[6:]
            time.sleep(0.25)
        return False, "Tempo esgotado aguardando formatação elevada."
    finally:
        try:
            os.unlink(status_path)
        except OSError:
            pass


def format_sd_for_picostation(
    disk: RemovableDisk,
    label: str = "PICOSTATION",
    cluster_kb: Optional[int] = None,
    fs_type: str = "exfat",
) -> Tuple[bool, str]:
    """Dispatch formatting to current OS backend (requests elevation on demand)."""
    if cluster_kb is None:
        cluster_kb = recommend_cluster_kb(disk.size_bytes)
    fs = (fs_type or "exfat").strip().lower()
    if fs not in ("exfat", "fat32"):
        fs = "exfat"
    if sys.platform.startswith("linux"):
        return format_sd_linux(disk.device, label=label, cluster_kb=cluster_kb, fs_type=fs)
    if sys.platform == "win32":
        return launch_windows_uac_format(disk.disk_number, label=label, cluster_kb=cluster_kb, fs_type=fs)
    if sys.platform == "darwin":
        return format_sd_macos(disk.device, label=label, fs_type=fs)
    return False, f"Plataforma não suportada: {sys.platform}"


def handle_elevated_cli(argv: List[str]) -> Optional[int]:
    """If launched with --format-sd-elevated (Windows UAC), run and return exit code."""
    if "--format-sd-elevated" not in argv:
        return None
    disk_num = -1
    label = "PICOSTATION"
    cluster_kb = 32
    fs_type = "exfat"
    status_file: Optional[str] = None
    i = 0
    while i < len(argv):
        a = argv[i]
        if a == "--disk" and i + 1 < len(argv):
            disk_num = int(argv[i + 1]); i += 2
        elif a == "--label" and i + 1 < len(argv):
            label = argv[i + 1]; i += 2
        elif a == "--cluster-kb" and i + 1 < len(argv):
            cluster_kb = int(argv[i + 1]); i += 2
        elif a == "--fs" and i + 1 < len(argv):
            fs_type = argv[i + 1]; i += 2
        elif a == "--status-file" and i + 1 < len(argv):
            status_file = argv[i + 1]; i += 2
        else:
            i += 1
    return format_sd_windows_elevated(
        disk_num, label=label, cluster_kb=cluster_kb, status_file=status_file, fs_type=fs_type
    )
