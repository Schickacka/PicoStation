#!/usr/bin/env python3
"""
PicoManager 2.6 — Open-source SD Card Manager & PicoPlayer Audio Encoder.
PU-20 inspired desktop GUI (PT-BR / EN) for Linux and Windows.
Includes Forensics tab: sd-forensic CLI/JSON integration + PS1 image hash verifier.
"""

from __future__ import annotations

import json
import queue
import shutil
import subprocess
import sys
import threading
import tkinter as tk
import webbrowser
from pathlib import Path
from tkinter import colorchooser, filedialog, messagebox, ttk
from typing import Dict, List, Optional, Tuple

try:
    from PIL import Image, ImageDraw, ImageTk
except ImportError:
    Image = ImageDraw = ImageTk = None  # type: ignore

import sd_format

from core import (
    AUDIO_EXTS,
    BUTTON_OPTIONS,
    FFMPEG_DOWNLOAD_URL,
    LANGUAGES,
    PU20_PRESET,
    PM_CLASSIC_PRESET,
    GameEntry,
    IMG_STATUS_CORRUPT,
    IMG_STATUS_HASH_MISMATCH,
    IMG_STATUS_REDUMP_OK,
    ImageVerificationCancelled,
    MenuConfigData,
    build_picoplayer_index,
    convert_audio_for_picoplayer,
    convert_image_to_cov,
    convert_image_to_wallpaper,
    decode_cov_to_ppm,
    detect_default_db_dir,
    find_bundled_redump_dat,
    find_ffmpeg,
    find_sd_forensic_binary,
    get_app_dir,
    list_sd_games,
    list_storage_drives,
    load_config_ini,
    save_config_ini,
    scan_and_populate_sd,
    verify_ps1_images,
)

APP_VERSION = "2.6"

# Status colors (matching sd-forensic / PicoManager banner symbols)
STATUS_OK = "#38D878"
STATUS_WARN = "#FFD56B"
STATUS_BAD = "#FF5A6E"


def _fmt_size(n: int) -> str:
    v = float(n)
    for unit in ("B", "KiB", "MiB", "GiB", "TiB"):
        if abs(v) < 1024.0 or unit == "TiB":
            return f"{v:.0f} {unit}" if unit == "B" else f"{v:.2f} {unit}"
        v /= 1024.0
    return f"{n} B"

# PU-20 Palette
BG_DEEP   = "#06081E"
BG_DEEP_RGB = (6, 8, 30)
BG_PANEL  = "#121740"
BG_CARD   = "#1A2156"
BORDER_HI = "#3141C5"
ACCENT    = "#3E52E8"
ACCENT_HI = "#6278FF"
FG_MAIN   = "#F4F7FF"
FG_DIM    = "#9AA8DF"

STRINGS: Dict[str, Dict[str, str]] = {
    "pt": {
        "title": "PicoManager",
        "sd_label": "Cartão SD:",
        "show_fixed": "Mostrar fixos / pasta local",
        "browse_folder": "Pasta...",
        "refresh": "↻",
        "db_label": "Banco (/covers):",
        "db_auto": "Detectado automaticamente",
        "tab_covers": "  Capas  ",
        "tab_settings": "  Configurações  ",
        "tab_player": "  PicoPlayer  ",
        "cue_style": "Imagem do Disco:",
        "folder_style": "Imagem da Capa:",
        "apply_folders": "Aplicar capas nas pastas",
        "copy_cht": "Copiar Cheats (.cht)",
        "copy_lsd": "Copiar LibCrypt (.lsd)",
        "overwrite": "Sobrescrever existentes",
        "btn_autoscan": "Auto-instalar do Banco",
        "btn_rescan": "Recarregar Lista",
        "btn_set_disc": "Selecionar Imagem do Disco",
        "btn_set_folder": "Selecionar Imagem da Capa",
        "no_cover": "Sem capa\n128×128",
        "col_game": "Jogo (.cue)",
        "col_id": "Game ID",
        "col_cov": "Capa",
        "col_cht": "CHT",
        "col_lsd": "LSD",
        "cfg_bg_note": "O fundo padrão do PicoMenu é preservado automaticamente (exceto se ativar Wallpaper).",
        "lbl_filelist": "Fundo da Lista:",
        "lbl_frame": "Borda do Retângulo:",
        "lbl_cursor": "Barra de Seleção:",
        "lbl_text": "Cor do Texto:",
        "preset_pu20": "Tema Padrão",
        "preset_pm": "Tema Clássico",
        "lbl_menu_lang": "Idioma do PicoMenu:",
        "lbl_app_lang": "Idioma do PicoManager:",
        "lbl_style": "Estilo da Lista:",
        "style_0": "0 - Com Capas (Padrão)",
        "style_1": "1 - Tela Cheia",
        "lbl_open": "Botão Abrir:",
        "lbl_back": "Botão Voltar:",
        "lbl_screensaver": "Protetor de Tela:",
        "ss_0": "Desligado",
        "ss_30": "30 segundos",
        "ss_60": "60 segundos (Padrão)",
        "ss_120": "2 minutos",
        "ss_300": "5 minutos",
        "ss_600": "10 minutos",
        "lbl_autostart": "Autoinício (Último Jogo):",
        "as_0": "Desativado",
        "as_3": "3 seg",
        "as_5": "5 seg",
        "as_10": "10 seg",
        "lbl_ppskin": "Tema PicoPlayer:",
        "ppskin_0": "0 - PlayStation (Clássico)",
        "ppskin_1": "1 - PSone (Claro)",
        "chk_wp": "Usar Wallpaper customizado (background.raw)",
        "btn_save_cfg": "Salvar config.ini no SD",
        "btn_make_wp": "Criar Wallpaper (PNG/JPG)",
        "preview_title": "Prévia do PicoMenu:",
        "audio_qual": "Qualidade (44.1 kHz Estéreo):",
        "audio_src": "Origem selecionada:",
        "audio_src_none": "(Nenhum arquivo ou pasta selecionado)",
        "chk_id3": "Buscar tags ID3 e capa automaticamente online",
        "btn_pick_one": "Selecionar 1 Arquivo...",
        "btn_pick_dir": "Selecionar Pasta (Lote)...",
        "btn_build_toc": "Gerar/Atualizar TOC (index.pp)",
        "btn_start_conv": "Iniciar Conversão → SD:/PicoPlayer/",
        "warn_audio_src": "Selecione primeiro um arquivo de áudio ou uma pasta.",
        "warn_sd": "Selecione primeiro o Cartão SD (ou marque 'Mostrar fixos / pasta local' e escolha uma pasta).",
        "warn_db": "Pasta do banco (/covers) não encontrada. Coloque a pasta 'covers/' ao lado do PicoManager ou selecione-a acima.",
        "warn_sel": "Clique em um jogo na lista primeiro.",
        "saved_ok": "Salvo com sucesso!",
        "btn_format_sd": "Formatar SD",
        "fmt_title": "Formatar Cartão SD para PicoStation",
        "fmt_desc": "Formata um cartão SD/USB removível no padrão recomendado:\nMBR (DOS)  •  Alinhamento 4 MiB  •  exFAT (padrão) ou FAT32  •  32/64 KB\n\nA elevação de administrador é solicitada apenas ao clicar em Formatar.",
        "fmt_fs_label": "Sistema de arquivos:",
        "fmt_fs_exfat": "exFAT (Recomendado)",
        "fmt_fs_fat32": "FAT32",
        "fmt_exfat_missing": "Pacote 'exfatprogs' ausente no Linux! Para formatar em exFAT, instale com:\n  {cmd}\nou troque para FAT32 abaixo.",
        "fmt_no_disk": "Nenhum cartão SD / USB removível encontrado.",
        "fmt_confirm_title": "Confirmar Formatação",
        "fmt_confirm_body": "TODOS os dados de:\n\n{disk}\n\nserão apagados permanentemente.\nDeseja continuar?",
        "fmt_running": "Formatando cartão SD (aguarde)...",
        "fmt_ok": "Cartão formatado com sucesso!",
        "fmt_err": "Falha ao formatar SD",
        "fmt_cancel": "Cancelar",
        "fmt_start": "Formatar agora",
        # Forensics tab
        "tab_forensics": "  Forensics  ",
        "fx_title": "sd-forensic — Diagnóstico de Cartão SD / USB",
        "fx_target": "Unidade/Pasta:",
        "fx_pick_folder": "Pasta...",
        "fx_mode": "Modo:",
        "fx_mode_quick": "Quick anti-fake",
        "fx_mode_full": "Full 100%",
        "fx_mode_map": "Mapa de blocos",
        "fx_quick_size": "Alvo Quick:",
        "fx_size_start": "Início (512 MiB)",
        "fx_size_end": "Fim (espaço livre)",
        "fx_pre_clean": "Pré-limpeza (__sdtest_*)",
        "fx_delete_after": "Apagar arquivos de teste ao final",
        "fx_warn": "Atenção: o diagnóstico grava e verifica arquivos temporários __sdtest_*.bin no espaço livre do alvo (não formata, mas ocupa o cartão durante o teste).",
        "fx_start": "Iniciar Diagnóstico",
        "fx_abort": "Cancelar / Abortar",
        "fx_browse_bin": "Procurar binário...",
        "fx_open_gui": "Abrir sd-forensic (GUI)",
        "fx_bin_found": "Binário: {path}",
        "fx_bin_missing": "Binário sd-forensic não encontrado",
        "fx_select_bin_title": "Selecione o executável sd-forensic",
        "fx_confirm_title": "Confirmar diagnóstico forense",
        "fx_confirm_body": "O diagnóstico forense gravará arquivos temporários __sdtest_*.bin e fará leitura/verificação no alvo:\n\n{alvo}\nModo: {modo}\n\nNão formata o cartão. Continuar?",
        "fx_status_idle": "Pronto.",
        "fx_status_running": "Executando...",
        "fx_status_finished": "Concluído.",
        "fx_status_cancelled": "Cancelado.",
        "fx_status_error": "Falha ao executar sd-forensic.",
        "fx_needs_target": "Selecione uma unidade/pasta válida primeiro.",
        "fx_binary_missing_body": "Binário 'sd-forensic' não encontrado.\nCompile com 'cargo build --release --manifest-path sd-forensic/Cargo.toml' ou use 'Procurar binário...' para apontar um executável.",
        "fx_open_gui_fail": "Não foi possível abrir sd-forensic: {e}",
        "fx_save_report": "Salvar Relatório (.json)...",
        "fx_no_report": "Nenhum relatório para salvar.",
        "fx_report_saved": "Relatório salvo em {path}",
        "fx_cancelling": "Cancelando...",
        "fx_no_target": "Nenhum alvo selecionado.",
        # Image Verifier add-in
        "vi_title": "Verificador de Imagens (Hash / Integridade)",
        "vi_sd": "SD selecionado:",
        "vi_dat_label": ".dat Redump (opcional):",
        "vi_pick_dat": "Procurar .dat...",
        "vi_clear_dat": "Limpar",
        "vi_dat_dialog": "Arquivo .dat do Redump (XML ou .zip)",
        "vi_dat_bundled_note": "Base Redump oficial embutida ativa",
        "vi_dat_external_note": "Arquivo .dat externo selecionado",
        "vi_dat_none_note": "Nenhum .dat selecionado (apenas integridade estrutural)",
        "vi_start": "Verificar Imagens",
        "vi_cancel": "Cancelar",
        "vi_wait": "Aguardando...",
        "vi_running": "Verificando...",
        "vi_cancelling": "Cancelando...",
        "vi_cancelled": "Verificação cancelada.",
        "vi_done": "Verificação concluída: {count} imagem(ns).",
        "vi_no_images": "Nenhuma imagem PS1 encontrada no SD.",
        "vi_error_title": "Verificador de Imagens",
        "vi_col_file": "Arquivo",
        "vi_col_kind": "Tipo",
        "vi_col_size": "Tamanho",
        "vi_col_crc": "CRC32",
        "vi_col_md5": "MD5",
        "vi_col_sha1": "SHA-1",
        "vi_col_status": "Status",
        "vi_col_details": "Detalhes",
        "vi_scanning": "Escaneando imagens...",
        "vi_partial": "Cancelado com {count} imagem(ns) processada(s).",
    },
    "en": {
        "title": "PicoManager",
        "sd_label": "SD Card:",
        "show_fixed": "Show fixed drives / local folder",
        "browse_folder": "Folder...",
        "refresh": "↻",
        "db_label": "Database (/covers):",
        "db_auto": "Auto-detected",
        "tab_covers": "  Covers  ",
        "tab_settings": "  Settings  ",
        "tab_player": "  PicoPlayer  ",
        "cue_style": "Disc Image:",
        "folder_style": "Cover Image:",
        "apply_folders": "Apply covers to folders",
        "copy_cht": "Copy Cheats (.cht)",
        "copy_lsd": "Copy LibCrypt (.lsd)",
        "overwrite": "Overwrite existing files",
        "btn_autoscan": "Auto-Install from DB",
        "btn_rescan": "Reload List",
        "btn_set_disc": "Select Disc Image",
        "btn_set_folder": "Select Cover Image",
        "no_cover": "No cover\n128×128",
        "col_game": "Game (.cue)",
        "col_id": "Game ID",
        "col_cov": "Cov",
        "col_cht": "CHT",
        "col_lsd": "LSD",
        "cfg_bg_note": "The default PicoMenu background is preserved automatically (unless Wallpaper is enabled).",
        "lbl_filelist": "List Box Fill:",
        "lbl_frame": "Rectangle Border:",
        "lbl_cursor": "Selection Bar:",
        "lbl_text": "Text Color:",
        "preset_pu20": "Default Theme",
        "preset_pm": "Classic Theme",
        "lbl_menu_lang": "PicoMenu Language:",
        "lbl_app_lang": "PicoManager Language:",
        "lbl_style": "Menu Style:",
        "style_0": "0 - With Covers (Default)",
        "style_1": "1 - Full Width",
        "lbl_open": "Open Button:",
        "lbl_back": "Back Button:",
        "lbl_screensaver": "Screensaver:",
        "ss_0": "Off",
        "ss_30": "30 seconds",
        "ss_60": "60 seconds (Default)",
        "ss_120": "2 minutes",
        "ss_300": "5 minutes",
        "ss_600": "10 minutes",
        "lbl_autostart": "Autostart (Last Game):",
        "as_0": "Disabled",
        "as_3": "3 sec",
        "as_5": "5 sec",
        "as_10": "10 sec",
        "lbl_ppskin": "PicoPlayer Theme:",
        "ppskin_0": "0 - PlayStation (Classic)",
        "ppskin_1": "1 - PSone (Light)",
        "chk_wp": "Use custom Wallpaper (background.raw)",
        "btn_save_cfg": "Save config.ini to SD",
        "btn_make_wp": "Create Wallpaper (PNG/JPG)",
        "preview_title": "PicoMenu Preview:",
        "audio_qual": "Output Quality (44.1 kHz Stereo):",
        "audio_src": "Selected Source:",
        "audio_src_none": "(No file or folder selected)",
        "chk_id3": "Auto-fetch ID3 tags & album art online",
        "btn_pick_one": "Select 1 File...",
        "btn_pick_dir": "Select Folder (Batch)...",
        "btn_build_toc": "Build/Update TOC (index.pp)",
        "btn_start_conv": "Start Conversion → SD:/PicoPlayer/",
        "warn_audio_src": "Select an audio file or folder first.",
        "warn_sd": "Select an SD Card first (or check 'Show fixed drives / local folder' and pick a folder).",
        "warn_db": "Database (/covers) folder not found. Place 'covers/' next to PicoManager or select it above.",
        "warn_sel": "Click a game in the list first.",
        "saved_ok": "Saved successfully!",
        "btn_format_sd": "Format SD",
        "fmt_title": "Format SD Card for PicoStation",
        "fmt_desc": "Formats a removable SD/USB card with the optimal PicoStation layout:\nMBR (DOS)  •  4 MiB Alignment  •  exFAT (default) or FAT32  •  32/64 KB\n\nAdministrator elevation is requested only when you click Format.",
        "fmt_fs_label": "Filesystem:",
        "fmt_fs_exfat": "exFAT (Recommended)",
        "fmt_fs_fat32": "FAT32",
        "fmt_exfat_missing": "'exfatprogs' is not installed on Linux! To format as exFAT, run:\n  {cmd}\nor switch to FAT32 below.",
        "fmt_no_disk": "No removable SD / USB card found.",
        "fmt_confirm_title": "Confirm Format",
        "fmt_confirm_body": "ALL data on:\n\n{disk}\n\nwill be permanently erased.\nContinue?",
        "fmt_running": "Formatting SD card (please wait)...",
        "fmt_ok": "SD card formatted successfully!",
        "fmt_err": "SD format failed",
        "fmt_cancel": "Cancel",
        "fmt_start": "Format now",
        # Forensics tab
        "tab_forensics": "  Forensics  ",
        "fx_title": "sd-forensic — SD / USB Card Diagnostics",
        "fx_target": "Drive/Folder:",
        "fx_pick_folder": "Folder...",
        "fx_mode": "Mode:",
        "fx_mode_quick": "Quick anti-fake",
        "fx_mode_full": "Full 100%",
        "fx_mode_map": "Block map",
        "fx_quick_size": "Quick target:",
        "fx_size_start": "Start (512 MiB)",
        "fx_size_end": "End (free space)",
        "fx_pre_clean": "Pre-clean (__sdtest_*)",
        "fx_delete_after": "Delete test files after",
        "fx_warn": "Warning: diagnostics write and verify temporary __sdtest_*.bin files in the target's free space (does not format, but fills the card during the test).",
        "fx_start": "Start Diagnostics",
        "fx_abort": "Cancel / Abort",
        "fx_browse_bin": "Locate binary...",
        "fx_open_gui": "Open sd-forensic (GUI)",
        "fx_bin_found": "Binary: {path}",
        "fx_bin_missing": "sd-forensic binary not found",
        "fx_select_bin_title": "Select the sd-forensic executable",
        "fx_confirm_title": "Confirm forensic diagnostics",
        "fx_confirm_body": "Forensic diagnostics will write temporary __sdtest_*.bin files and perform read/verify checks on:\n\n{alvo}\nMode: {modo}\n\nIt does not format the card. Continue?",
        "fx_status_idle": "Ready.",
        "fx_status_running": "Running...",
        "fx_status_finished": "Finished.",
        "fx_status_cancelled": "Cancelled.",
        "fx_status_error": "Failed to run sd-forensic.",
        "fx_needs_target": "Select a valid drive/folder first.",
        "fx_binary_missing_body": "Binary 'sd-forensic' not found.\nBuild it with 'cargo build --release --manifest-path sd-forensic/Cargo.toml' or use 'Locate binary...' to point to an executable.",
        "fx_open_gui_fail": "Could not open sd-forensic: {e}",
        "fx_save_report": "Save Report (.json)...",
        "fx_no_report": "No report to save.",
        "fx_report_saved": "Report saved to {path}",
        "fx_cancelling": "Cancelling...",
        "fx_no_target": "No target selected.",
        # Image Verifier add-in
        "vi_title": "Image Verifier (Hash / Integrity)",
        "vi_sd": "Selected SD:",
        "vi_dat_label": "Redump .dat (optional):",
        "vi_pick_dat": "Browse .dat...",
        "vi_clear_dat": "Clear",
        "vi_dat_dialog": "Redump .dat file (XML or .zip)",
        "vi_dat_bundled_note": "Official bundled Redump database active",
        "vi_dat_external_note": "External .dat file selected",
        "vi_dat_none_note": "No .dat selected (structural integrity only)",
        "vi_start": "Verify Images",
        "vi_cancel": "Cancel",
        "vi_wait": "Idle...",
        "vi_running": "Verifying...",
        "vi_cancelling": "Cancelling...",
        "vi_cancelled": "Verification cancelled.",
        "vi_done": "Verification finished: {count} image(s).",
        "vi_no_images": "No PS1 images found on SD.",
        "vi_error_title": "Image Verifier",
        "vi_col_file": "File",
        "vi_col_kind": "Type",
        "vi_col_size": "Size",
        "vi_col_crc": "CRC32",
        "vi_col_md5": "MD5",
        "vi_col_sha1": "SHA-1",
        "vi_col_status": "Status",
        "vi_col_details": "Details",
        "vi_scanning": "Scanning images...",
        "vi_partial": "Cancelled with {count} image(s) processed.",
    },
}


class PicoManagerApp(tk.Tk):
    def __init__(self) -> None:
        super().__init__()
        self.app_lang = "pt"
        self.geometry("1020x700")
        self.minsize(980, 640)
        self.configure(bg=BG_DEEP)

        # Fix Tk Combobox dropdown listbox colors globally
        self.option_add("*TCombobox*Listbox.background", BG_CARD)
        self.option_add("*TCombobox*Listbox.foreground", FG_MAIN)
        self.option_add("*TCombobox*Listbox.selectBackground", ACCENT)
        self.option_add("*TCombobox*Listbox.selectForeground", "#FFFFFF")

        self.sd_path: Optional[Path] = None
        self.drive_map: Dict[str, str] = {}
        self.show_fixed_var = tk.BooleanVar(value=False)
        self.drive_var = tk.StringVar(value="")

        default_db = detect_default_db_dir()
        self.db_var = tk.StringVar(value=str(default_db) if default_db else "")

        self.cfg = MenuConfigData()
        self.games: List[GameEntry] = []
        self.selected_game: Optional[GameEntry] = None
        self._cov_photo_folder = None
        self._cov_photo_disc = None
        self._app_icon_photo = None
        self.busy = False

        # Forensics tab state (persists across UI rebuilds / language changes)
        self.forensics_running = False
        self.forensics_proc: Optional[subprocess.Popen] = None
        self.forensics_stop = threading.Event()
        self.forensics_queue: "queue.Queue[tuple]" = queue.Queue()
        self.forensics_report: Optional[dict] = None
        self.forensics_bin_path: Optional[Path] = find_sd_forensic_binary()
        self.forensics_target_var = tk.StringVar(value=str(self.sd_path) if self.sd_path else "")
        self.forensics_mode_var = tk.StringVar()
        self.forensics_size_var = tk.StringVar()
        self.forensics_pre_clean_var = tk.BooleanVar(value=False)
        self.forensics_delete_after_var = tk.BooleanVar(value=True)
        self.fx_status_var = tk.StringVar()
        self.fx_result_var = tk.StringVar(value="")
        self.fx_progress_pct = 0.0
        self.fx_log_lines: List[Tuple[str, str]] = []
        self._fx_size_map: Dict[str, str] = {}

        # Image verifier add-in state
        self.img_verify_running = False
        self.img_verify_cancel = threading.Event()
        self.img_verify_queue: "queue.Queue[tuple]" = queue.Queue()
        self.img_sd_var = tk.StringVar(value=str(self.sd_path) if self.sd_path else "")
        self.img_dat_path_var = tk.StringVar(value="")
        self.img_dat_note_var = tk.StringVar(value="")
        self.img_status_var = tk.StringVar()
        self.img_group_by_game_var = tk.BooleanVar(value=False)
        self.img_filter_var = tk.StringVar(value="Todos")
        self.copy_cov_to_db_var = tk.BooleanVar(value=True)
        self.img_results: List[object] = []
        self.img_log_lines: List[str] = []

        self._set_window_icon()
        self._setup_styles()
        self._build_ui()
        self._refresh_drives()
        self._refresh_config_ui()
        self.after(100, self._poll_forensics_queues)
        self.after(250, self._check_ffmpeg_on_startup)

    def _check_ffmpeg_on_startup(self) -> None:
        if find_ffmpeg():
            return
        self._show_ffmpeg_missing_dialog()

    def _show_ffmpeg_missing_dialog(self) -> None:
        ffmpeg_dir = get_app_dir() / "ffmpeg"
        dlg = tk.Toplevel(self)
        dlg.title("FFmpeg não encontrado" if self.app_lang == "pt" else "FFmpeg not found")
        dlg.configure(bg=BG_PANEL)
        dlg.resizable(False, False)
        dlg.transient(self)
        dlg.grab_set()

        frame = tk.Frame(dlg, bg=BG_PANEL, padx=20, pady=18)
        frame.pack(fill="both", expand=True)

        if self.app_lang == "pt":
            heading = "FFmpeg não encontrado"
            body = (
                "O FFmpeg é necessário para converter músicas para o PicoPlayer.\n"
                "(As funções de jogos, capas .cov, config.ini e índice index.pp continuam funcionando normalmente.)\n\n"
                "Para ativar a conversão de áudio, baixe o FFmpeg oficial e coloque os arquivos\n"
                "ffmpeg e ffprobe dentro da pasta abaixo (ou instale no PATH do sistema):"
            )
            btn_dl = "Baixar FFmpeg (Site Oficial)"
            btn_ok = "Continuar"
        else:
            heading = "FFmpeg not found"
            body = (
                "FFmpeg is required to convert music for PicoPlayer.\n"
                "(Games, .cov covers, config.ini, and index.pp TOC still work normally.)\n\n"
                "To enable audio conversion, download official FFmpeg and place\n"
                "ffmpeg and ffprobe inside the folder below (or install to system PATH):"
            )
            btn_dl = "Download FFmpeg (Official Site)"
            btn_ok = "Continue"

        tk.Label(
            frame, text=heading, bg=BG_PANEL, fg="#FFD56B",
            font=("DejaVu Sans", 12, "bold"), anchor="w",
        ).pack(fill="x", pady=(0, 8))

        tk.Label(
            frame, text=body, bg=BG_PANEL, fg=FG_MAIN,
            font=("DejaVu Sans", 9), justify="left", anchor="w",
        ).pack(fill="x", pady=(0, 8))

        path_box = tk.Entry(
            frame, bg=BG_CARD, fg="#8BE9FD", relief="flat",
            font=("DejaVu Sans Mono", 9), readonlybackground=BG_CARD,
        )
        path_box.insert(0, str(ffmpeg_dir))
        path_box.configure(state="readonly")
        path_box.pack(fill="x", ipady=5, pady=(0, 10))

        link_lbl = tk.Label(
            frame, text=FFMPEG_DOWNLOAD_URL, bg=BG_PANEL, fg="#6FB1FF",
            font=("DejaVu Sans", 9, "underline"), cursor="hand2", anchor="w",
        )
        link_lbl.pack(fill="x", pady=(0, 14))
        link_lbl.bind("<Button-1>", lambda _e: webbrowser.open(FFMPEG_DOWNLOAD_URL))

        btns = tk.Frame(frame, bg=BG_PANEL)
        btns.pack(fill="x")
        tk.Button(
            btns, text=btn_dl, bg=ACCENT, fg="#FFFFFF", relief="flat",
            font=("DejaVu Sans", 9, "bold"), padx=12, pady=6, cursor="hand2",
            command=lambda: webbrowser.open(FFMPEG_DOWNLOAD_URL),
        ).pack(side="left")
        tk.Button(
            btns, text=btn_ok, bg=BG_CARD, fg=FG_MAIN, relief="flat",
            font=("DejaVu Sans", 9), padx=14, pady=6, cursor="hand2",
            command=dlg.destroy,
        ).pack(side="right")

        dlg.update_idletasks()
        x = self.winfo_rootx() + max(0, (self.winfo_width() - dlg.winfo_width()) // 2)
        y = self.winfo_rooty() + max(0, (self.winfo_height() - dlg.winfo_height()) // 2)
        dlg.geometry(f"+{x}+{y}")

    def _set_window_icon(self) -> None:
        base = Path(getattr(sys, "_MEIPASS", Path(__file__).resolve().parent))
        ico = base / "assets" / "icon.ico"
        png = base / "assets" / "icon.png"
        try:
            if sys.platform.startswith("win") and ico.is_file():
                self.iconbitmap(default=str(ico))
        except Exception:
            pass
        try:
            if png.is_file():
                self._app_icon_photo = tk.PhotoImage(file=str(png))
                self.iconphoto(True, self._app_icon_photo)
        except Exception:
            pass

    def t(self, key: str) -> str:
        return STRINGS[self.app_lang].get(key, key)

    def _setup_styles(self) -> None:
        style = ttk.Style(self)
        try:
            style.theme_use("clam")
        except tk.TclError:
            pass
        style.configure(".", background=BG_DEEP, foreground=FG_MAIN, font=("DejaVu Sans", 10))
        style.configure("TFrame", background=BG_DEEP)
        style.configure("Panel.TFrame", background=BG_PANEL)
        style.configure("Card.TFrame", background=BG_CARD)
        style.configure("TLabel", background=BG_DEEP, foreground=FG_MAIN)
        style.configure("Panel.TLabel", background=BG_PANEL, foreground=FG_MAIN)
        style.configure("Dim.TLabel", background=BG_PANEL, foreground=FG_DIM, font=("DejaVu Sans", 9))
        style.configure("Card.TLabel", background=BG_CARD, foreground=FG_MAIN)
        style.configure("CardDim.TLabel", background=BG_CARD, foreground=FG_DIM, font=("DejaVu Sans", 9))
        style.configure("CardBold.TLabel", background=BG_CARD, foreground=FG_MAIN, font=("DejaVu Sans", 10, "bold"))
        style.configure("Card.TCheckbutton", background=BG_CARD, foreground=FG_MAIN)
        style.map("Card.TCheckbutton", background=[("active", BG_CARD)], foreground=[("active", "#FFFFFF")])
        style.configure("TRadiobutton", background=BG_PANEL, foreground=FG_MAIN)
        style.map("TRadiobutton", background=[("active", BG_PANEL)], foreground=[("active", "#FFFFFF")])
        style.configure("TCheckbutton", background=BG_PANEL, foreground=FG_MAIN)
        style.map("TCheckbutton", background=[("active", BG_PANEL)], foreground=[("active", "#FFFFFF")])
        style.configure("TButton", background=ACCENT, foreground="#FFFFFF", padding=(11, 6), borderwidth=1, relief="flat")
        style.map("TButton", background=[("active", ACCENT_HI), ("disabled", "#252B58")])
        style.configure("TEntry", fieldbackground=BG_CARD, foreground=FG_MAIN, insertcolor=FG_MAIN, bordercolor=BORDER_HI)
        style.configure("TCombobox", fieldbackground=BG_CARD, background=BG_CARD, foreground=FG_MAIN, arrowcolor=FG_MAIN, bordercolor=BORDER_HI)
        style.map("TCombobox", fieldbackground=[("readonly", BG_CARD)], foreground=[("readonly", FG_MAIN)], selectbackground=[("readonly", BG_CARD)], selectforeground=[("readonly", FG_MAIN)])
        style.configure("TNotebook", background=BG_DEEP, borderwidth=0, tabmargins=[2, 4, 2, 0])
        style.configure("TNotebook.Tab", background=BG_PANEL, foreground=FG_DIM, padding=(18, 8), font=("DejaVu Sans", 10, "bold"))
        style.map(
            "TNotebook.Tab",
            background=[("selected", ACCENT)],
            foreground=[("selected", "#FFFFFF")],
            expand=[("selected", [0, 0, 0, 0])],
            padding=[("selected", (18, 8))],
        )
        style.configure("Horizontal.TProgressbar", troughcolor=BG_CARD, background=ACCENT_HI, bordercolor=BORDER_HI)
        style.configure("Treeview", background=BG_DEEP, fieldbackground=BG_DEEP, foreground=FG_MAIN, rowheight=24, bordercolor=BORDER_HI)
        style.configure("Treeview.Heading", background=BG_CARD, foreground="#FFFFFF", font=("DejaVu Sans", 9, "bold"), relief="flat")
        style.map("Treeview", background=[("selected", ACCENT)], foreground=[("selected", "#FFFFFF")])

    def _build_ui(self) -> None:
        for child in self.winfo_children():
            child.destroy()

        self.title(self.t("title"))

        # PU-20 Concentric-Rings Header Banner
        banner = tk.Canvas(self, height=58, bg=BG_DEEP, highlightthickness=0)
        banner.pack(fill="x", padx=0, pady=0)
        for r, col in [(170, "#0D1138"), (130, "#141A52"), (95, "#1E2772"), (62, "#2B3798"), (34, "#4050C8")]:
            banner.create_oval(220 - r, 29 - r, 220 + r, 29 + r, fill=col, outline="")

        # PlayStation symbols: Triangle (green), Circle (red), Cross (blue), Square (pink)
        # Triangle
        banner.create_polygon(28, 20, 19, 37, 37, 37, outline="#38D878", fill="", width=2.4)
        # Circle
        banner.create_oval(47, 20, 65, 38, outline="#FF5A6E", width=2.4)
        # Cross
        banner.create_line(75, 21, 91, 37, fill="#6A9CFF", width=2.6)
        banner.create_line(91, 21, 75, 37, fill="#6A9CFF", width=2.6)
        # Square
        banner.create_rectangle(102, 21, 118, 37, outline="#E874D0", width=2.4)

        # Title Box (like PU-20 header) + version on top-right
        banner.create_rectangle(140, 12, 336, 46, fill="#080B24", outline=BORDER_HI, width=2)
        banner.create_text(238, 29, text="PICOMANAGER", fill="#FFFFFF", font=("DejaVu Sans", 12, "bold"))
        ver_text_id = banner.create_text(944, 29, text=f"v{APP_VERSION}", anchor="e", fill=FG_DIM, font=("DejaVu Sans", 10, "bold"))
        banner.bind("<Configure>", lambda e, tid=ver_text_id: banner.coords(tid, e.width - 16, 29))

        # Top Storage & DB Bar
        bar = tk.Frame(self, bg=BG_PANEL, highlightbackground=BORDER_HI, highlightthickness=1)
        bar.pack(fill="x", padx=10, pady=(6, 6))
        inner = ttk.Frame(bar, style="Panel.TFrame", padding=10)
        inner.pack(fill="x")

        self._shield_icon = self._make_uac_shield_icon()

        ttk.Label(inner, text=self.t("sd_label"), style="Panel.TLabel").grid(row=0, column=0, sticky="w")
        self.drive_combo = ttk.Combobox(inner, textvariable=self.drive_var, state="readonly", width=42)
        self.drive_combo.grid(row=0, column=1, padx=6, sticky="ew")
        self.drive_combo.bind("<<ComboboxSelected>>", self._on_drive_selected)

        ttk.Button(inner, text=self.t("refresh"), width=3, command=self._refresh_drives).grid(row=0, column=2, padx=(0, 6))
        self.btn_browse_sd = ttk.Button(inner, text=self.t("browse_folder"), command=self._choose_sd_folder)
        self.btn_browse_sd.grid(row=0, column=3, padx=(0, 6), sticky="ew")
        fmt_kw = {"image": self._shield_icon, "compound": "left"} if self._shield_icon else {}
        self.btn_format_sd = ttk.Button(inner, text=self.t("btn_format_sd"), command=self._open_format_sd_dialog, **fmt_kw)
        self.btn_format_sd.grid(row=0, column=4, padx=(0, 8), sticky="ew")
        ttk.Checkbutton(inner, text=self.t("show_fixed"), variable=self.show_fixed_var, command=self._on_toggle_fixed).grid(row=0, column=5, padx=(2, 0), sticky="w")

        ttk.Label(inner, text=self.t("db_label"), style="Panel.TLabel").grid(row=1, column=0, sticky="w", pady=(6, 0))
        ttk.Entry(inner, textvariable=self.db_var, width=48).grid(row=1, column=1, columnspan=2, padx=6, pady=(6, 0), sticky="ew")
        ttk.Button(inner, text=self.t("browse_folder"), command=self._choose_db).grid(row=1, column=3, padx=(0, 6), pady=(6, 0), sticky="ew")
        db_status = self.t("db_auto") if self.db_var.get() else ""
        ttk.Label(inner, text=db_status, style="Dim.TLabel").grid(row=1, column=4, columnspan=2, sticky="w", padx=(10, 0), pady=(6, 0))
        inner.columnconfigure(1, weight=1)

        # Tabs: Capas | Configurações | PicoPlayer | Forensics
        self.nb = ttk.Notebook(self)
        self.nb.pack(fill="both", expand=True, padx=10, pady=(0, 10))

        self.tab_covers    = ttk.Frame(self.nb, style="Panel.TFrame", padding=10)
        self.tab_settings  = ttk.Frame(self.nb, style="Panel.TFrame", padding=12)
        self.tab_player    = ttk.Frame(self.nb, style="Panel.TFrame", padding=12)
        self.tab_forensics = ttk.Frame(self.nb, style="Panel.TFrame", padding=10)

        self.nb.add(self.tab_covers,    text=self.t("tab_covers"))
        self.nb.add(self.tab_settings,  text=self.t("tab_settings"))
        self.nb.add(self.tab_player,    text=self.t("tab_player"))
        self.nb.add(self.tab_forensics, text=self.t("tab_forensics"))

        self._build_covers_tab()
        self._build_settings_tab()
        self._build_player_tab()
        self._build_forensics_tab()

    # ------------------------------------------------------------------
    # Tab 1: Capas (Interactive game list + per-game disc/folder cover + batch)
    # ------------------------------------------------------------------
    def _build_covers_tab(self) -> None:
        f = self.tab_covers

        # Top batch controls
        top = ttk.Frame(f, style="Panel.TFrame")
        top.pack(fill="x", pady=(0, 8))

        self.cov_style_var = tk.StringVar(value="default")
        self.folder_cov_style_var = tk.StringVar(value="default")
        self.apply_folders_var = tk.BooleanVar(value=True)
        self.copy_cht_var = tk.BooleanVar(value=True)
        self.copy_lsd_var = tk.BooleanVar(value=True)
        self.overwrite_var = tk.BooleanVar(value=False)

        ttk.Label(top, text=self.t("folder_style"), style="Panel.TLabel").grid(row=0, column=0, sticky="w")
        ttk.Combobox(top, textvariable=self.folder_cov_style_var, values=["default", "3d", "cd"], width=10, state="readonly").grid(row=0, column=1, padx=(6, 12), sticky="w")
        ttk.Label(top, text=self.t("cue_style"), style="Panel.TLabel").grid(row=0, column=2, sticky="w")
        ttk.Combobox(top, textvariable=self.cov_style_var, values=["default", "3d", "cd"], width=10, state="readonly").grid(row=0, column=3, padx=6, sticky="w")

        chk_row = ttk.Frame(top, style="Panel.TFrame")
        chk_row.grid(row=1, column=0, columnspan=5, sticky="w", pady=(6, 0))
        ttk.Checkbutton(chk_row, text=self.t("apply_folders"), variable=self.apply_folders_var).pack(side="left", padx=(0, 14))
        ttk.Checkbutton(chk_row, text=self.t("copy_cht"), variable=self.copy_cht_var).pack(side="left", padx=(0, 14))
        ttk.Checkbutton(chk_row, text=self.t("copy_lsd"), variable=self.copy_lsd_var).pack(side="left", padx=(0, 14))
        ttk.Checkbutton(chk_row, text=self.t("overwrite"), variable=self.overwrite_var).pack(side="left")

        self.btn_scan = ttk.Button(top, text=self.t("btn_autoscan"), command=self._run_sd_scan)
        self.btn_scan.grid(row=0, column=5, rowspan=2, padx=(12, 4), sticky="nsew")
        ttk.Button(top, text=self.t("btn_rescan"), command=self._reload_game_list).grid(row=0, column=6, rowspan=2, sticky="nsew")
        top.columnconfigure(4, weight=1)

        # Main split: Left = Game Treeview, Right = Selected Game Cover Inspector
        body = ttk.Frame(f, style="Panel.TFrame")
        body.pack(fill="both", expand=True)

        left = ttk.Frame(body, style="Panel.TFrame")
        left.pack(side="left", fill="both", expand=True, padx=(0, 10))

        cols = ("game", "id", "cov", "cht", "lsd")
        self.tree = ttk.Treeview(left, columns=cols, show="headings", selectmode="browse")
        self.tree.heading("game", text=self.t("col_game"))
        self.tree.heading("id",   text=self.t("col_id"))
        self.tree.heading("cov",  text=self.t("col_cov"))
        self.tree.heading("cht",  text=self.t("col_cht"))
        self.tree.heading("lsd",  text=self.t("col_lsd"))
        self.tree.column("game", width=360, anchor="w")
        self.tree.column("id",   width=95,  anchor="center")
        self.tree.column("cov",  width=46,  anchor="center")
        self.tree.column("cht",  width=42,  anchor="center")
        self.tree.column("lsd",  width=42,  anchor="center")
        self.tree.bind("<<TreeviewSelect>>", self._on_game_select)

        sb = ttk.Scrollbar(left, orient="vertical", command=self.tree.yview)
        self.tree.configure(yscrollcommand=sb.set)
        self.tree.pack(side="left", fill="both", expand=True)
        sb.pack(side="right", fill="y")

        # Right inspector card (dual 128x128 preview: Cover + Disc)
        right = tk.Frame(body, bg=BG_CARD, highlightbackground=BORDER_HI, highlightthickness=1, width=292)
        right.pack(side="right", fill="y")
        right.pack_propagate(False)

        self.sel_title_lbl = tk.Label(right, text="—", bg=BG_CARD, fg=FG_MAIN, wraplength=272, font=("DejaVu Sans", 9, "bold"))
        self.sel_title_lbl.pack(pady=(10, 2), padx=8)
        self.sel_id_lbl = tk.Label(right, text="", bg=BG_CARD, fg=FG_DIM, font=("DejaVu Sans", 9))
        self.sel_id_lbl.pack(pady=(0, 6))

        prev_row = tk.Frame(right, bg=BG_CARD)
        prev_row.pack(pady=4, padx=8)

        col_l = tk.Frame(prev_row, bg=BG_CARD)
        col_l.pack(side="left", padx=(0, 6))
        tk.Label(col_l, text="Capa" if self.app_lang == "pt" else "Cover", bg=BG_CARD, fg=FG_DIM, font=("DejaVu Sans", 8, "bold")).pack(pady=(0, 3))
        self.cov_folder_canvas = tk.Canvas(col_l, width=128, height=128, bg=BG_DEEP, highlightbackground=BORDER_HI, highlightthickness=2)
        self.cov_folder_canvas.pack()
        self.cov_folder_canvas.create_text(64, 64, text=self.t("no_cover"), fill=FG_DIM, justify="center", font=("DejaVu Sans", 8))

        col_r = tk.Frame(prev_row, bg=BG_CARD)
        col_r.pack(side="left", padx=(6, 0))
        tk.Label(col_r, text="Disco" if self.app_lang == "pt" else "Disc", bg=BG_CARD, fg=FG_DIM, font=("DejaVu Sans", 8, "bold")).pack(pady=(0, 3))
        self.cov_disc_canvas = tk.Canvas(col_r, width=128, height=128, bg=BG_DEEP, highlightbackground=BORDER_HI, highlightthickness=2)
        self.cov_disc_canvas.pack()
        self.cov_disc_canvas.create_text(64, 64, text=self.t("no_cover"), fill=FG_DIM, justify="center", font=("DejaVu Sans", 8))

        ttk.Button(right, text=self.t("btn_set_folder"), command=lambda: self._assign_custom_cover(True)).pack(fill="x", padx=14, pady=(14, 6))
        ttk.Button(right, text=self.t("btn_set_disc"), command=lambda: self._assign_custom_cover(False)).pack(fill="x", padx=14, pady=(0, 6))
        ttk.Checkbutton(right, text="Copiar .cov para a database", variable=self.copy_cov_to_db_var).pack(anchor="w", padx=14, pady=(0, 8))

        self.games_prog = ttk.Progressbar(f, mode="determinate")
        self.games_prog.pack(fill="x", pady=(8, 4))
        self.games_status = ttk.Label(f, text="", style="Dim.TLabel")
        self.games_status.pack(anchor="w")

    # ------------------------------------------------------------------
    # Tab 2: Configurações (config.ini + PU-20 preserved background + App Lang)
    # ------------------------------------------------------------------
    def _build_settings_tab(self) -> None:
        f = self.tab_settings
        left = ttk.Frame(f, style="Panel.TFrame")
        left.pack(side="left", fill="both", expand=True, padx=(0, 14))
        right = ttk.Frame(f, style="Panel.TFrame")
        right.pack(side="right", fill="y")

        ttk.Label(left, text=self.t("cfg_bg_note"), style="Dim.TLabel", wraplength=480).grid(row=0, column=0, columnspan=3, sticky="w", pady=(0, 10))

        # Only the 4 colors that customize the PM list/border/cursor/text over the PU-20 rings!
        self.color_vars: Dict[str, tk.StringVar] = {}
        self.color_swatches: Dict[str, tk.Button] = {}
        color_rows = [
            ("filelist", self.t("lbl_filelist")),
            ("frame",    self.t("lbl_frame")),
            ("cursor",   self.t("lbl_cursor")),
            ("text",     self.t("lbl_text")),
        ]
        for idx, (key, label) in enumerate(color_rows, start=1):
            ttk.Label(left, text=label, style="Panel.TLabel").grid(row=idx, column=0, sticky="w", pady=4)
            var = tk.StringVar(value=getattr(self.cfg, key))
            self.color_vars[key] = var
            ttk.Entry(left, textvariable=var, width=10).grid(row=idx, column=1, padx=6, sticky="w")
            sw = tk.Button(left, text="   ", width=4, relief="flat", command=lambda k=key: self._pick_color(k))
            sw.grid(row=idx, column=2, padx=4, sticky="w")
            self.color_swatches[key] = sw

        self.menu_theme_var = tk.StringVar(value="PlayStation")
        ttk.Label(left, text="Tema do PicoMenu:", style="Panel.TLabel").grid(row=5, column=0, sticky="w", pady=(8, 4))
        cb_theme = ttk.Combobox(
            left,
            textvariable=self.menu_theme_var,
            values=["PlayStation", "PSone", "Midnight", "OLED", "Personalizado"],
            width=24,
            state="readonly",
        )
        cb_theme.grid(row=5, column=1, columnspan=2, sticky="w", padx=6, pady=(8, 4))
        cb_theme.bind("<<ComboboxSelected>>", self._on_menu_theme_selected)

        self.lang_var = tk.StringVar()
        ttk.Label(left, text=self.t("lbl_menu_lang"), style="Panel.TLabel").grid(row=6, column=0, sticky="w", pady=4)
        ttk.Combobox(left, textvariable=self.lang_var, values=[n for _, n in LANGUAGES], width=18, state="readonly").grid(row=6, column=1, columnspan=2, sticky="w", padx=6)

        self.app_lang_var = tk.StringVar(value="Português (BR)" if self.app_lang == "pt" else "English")
        ttk.Label(left, text=self.t("lbl_app_lang"), style="Panel.TLabel").grid(row=7, column=0, sticky="w", pady=4)
        cb_app = ttk.Combobox(left, textvariable=self.app_lang_var, values=["Português (BR)", "English"], width=18, state="readonly")
        cb_app.grid(row=7, column=1, columnspan=2, sticky="w", padx=6)
        cb_app.bind("<<ComboboxSelected>>", self._on_app_lang_change)

        self.style_var = tk.StringVar()
        ttk.Label(left, text=self.t("lbl_style"), style="Panel.TLabel").grid(row=8, column=0, sticky="w", pady=4)
        ttk.Combobox(left, textvariable=self.style_var, values=[self.t("style_0"), self.t("style_1")], width=24, state="readonly").grid(row=8, column=1, columnspan=2, sticky="w", padx=6)

        self.open_btn_var = tk.StringVar(value="X")
        self.back_btn_var = tk.StringVar(value="O")
        self.btn_layout_var = tk.StringVar(value="Ocidente (× Abrir / ○ Voltar)")
        ttk.Label(left, text="Padrão dos Botões:", style="Panel.TLabel").grid(row=9, column=0, sticky="w", pady=4)
        cb_btn_layout = ttk.Combobox(
            left,
            textvariable=self.btn_layout_var,
            values=["Ocidente (× Abrir / ○ Voltar)", "Ásia (○ Abrir / × Voltar)"],
            width=28,
            state="readonly",
        )
        cb_btn_layout.grid(row=9, column=1, columnspan=2, sticky="w", padx=6)
        cb_btn_layout.bind("<<ComboboxSelected>>", self._on_btn_layout_selected)

        self.save_target_var = tk.StringVar(value="config.ini no SD")
        ttk.Label(left, text="Onde salvar:", style="Panel.TLabel").grid(row=10, column=0, sticky="w", pady=4)
        ttk.Combobox(
            left,
            textvariable=self.save_target_var,
            values=["config.ini no SD", "Memory Card (Slot 1)"],
            width=24,
            state="readonly",
        ).grid(row=10, column=1, columnspan=2, sticky="w", padx=6)

        self._ss_options = [
            (0, self.t("ss_0")),
            (30, self.t("ss_30")),
            (60, self.t("ss_60")),
            (120, self.t("ss_120")),
            (300, self.t("ss_300")),
            (600, self.t("ss_600")),
        ]
        self.screensaver_var = tk.StringVar()
        ttk.Label(left, text=self.t("lbl_screensaver"), style="Panel.TLabel").grid(row=11, column=0, sticky="w", pady=4)
        self.cb_screensaver = ttk.Combobox(left, textvariable=self.screensaver_var, values=[n for _, n in self._ss_options], width=24, state="readonly")
        self.cb_screensaver.grid(row=11, column=1, columnspan=2, sticky="w", padx=6)

        self._as_options = [
            (0, self.t("as_0")),
            (3, self.t("as_3")),
            (5, self.t("as_5")),
            (10, self.t("as_10")),
        ]
        self.autostart_var = tk.StringVar()
        ttk.Label(left, text=self.t("lbl_autostart"), style="Panel.TLabel").grid(row=12, column=0, sticky="w", pady=4)
        self.cb_autostart = ttk.Combobox(left, textvariable=self.autostart_var, values=[n for _, n in self._as_options], width=24, state="readonly")
        self.cb_autostart.grid(row=12, column=1, columnspan=2, sticky="w", padx=6)

        self._ppskin_options = [
            (0, self.t("ppskin_0")),
            (1, self.t("ppskin_1")),
        ]
        self.ppskin_var = tk.StringVar()
        ttk.Label(left, text=self.t("lbl_ppskin"), style="Panel.TLabel").grid(row=13, column=0, sticky="w", pady=4)
        ttk.Combobox(left, textvariable=self.ppskin_var, values=[n for _, n in self._ppskin_options], width=24, state="readonly").grid(row=13, column=1, columnspan=2, sticky="w", padx=6)

        self.wp_var = tk.BooleanVar(value=False)
        ttk.Checkbutton(left, text=self.t("chk_wp"), variable=self.wp_var).grid(row=14, column=0, columnspan=3, sticky="w", pady=(8, 4))

        act = ttk.Frame(left, style="Panel.TFrame")
        act.grid(row=15, column=0, columnspan=3, sticky="w", pady=(10, 0))
        ttk.Button(act, text=self.t("btn_save_cfg"), command=self._save_cfg).pack(side="left")
        ttk.Button(act, text=self.t("btn_make_wp"), command=self._convert_wallpaper).pack(side="left", padx=8)

        ttk.Label(right, text=self.t("preview_title"), style="Panel.TLabel").pack(anchor="w", pady=(0, 6))
        self.preview = tk.Canvas(right, width=320, height=240, bg="#080828", highlightthickness=2, highlightbackground=BORDER_HI)
        self.preview.pack()

    # ------------------------------------------------------------------
    # Tab 3: PicoPlayer (Audio Encoder + Free Online ID3)
    # ------------------------------------------------------------------
    def _build_player_tab(self) -> None:
        f = self.tab_player
        top = ttk.Frame(f, style="Panel.TFrame")
        top.pack(fill="x", pady=(0, 8))

        self.audio_profile_var = tk.StringVar(value="VBR V0 (~245 kbps, LAME -V 0 -q 0 — Recomendado)")
        self.auto_id3_var = tk.BooleanVar(value=True)
        self.audio_src_var = tk.StringVar(value=self.t("audio_src_none"))
        self.pending_audio_files: List[Path] = []

        ttk.Label(top, text=self.t("audio_qual"), style="Panel.TLabel").grid(row=0, column=0, sticky="w")
        ttk.Combobox(
            top,
            textvariable=self.audio_profile_var,
            values=[
                "VBR V0 (~245 kbps, LAME -V 0 -q 0 — Recomendado)",
                "320 kbps CBR (LAME -b 320 -q 0)",
                "WAV 16-bit 44.1 kHz (Sem Perdas / CD)",
            ],
            width=48,
            state="readonly",
        ).grid(row=0, column=1, padx=8, sticky="w")

        ttk.Checkbutton(top, text=self.t("chk_id3"), variable=self.auto_id3_var).grid(row=0, column=2, sticky="w", padx=(14, 0))

        # Source selection row (shows selected file/folder path clearly before converting)
        src_row = ttk.Frame(f, style="Panel.TFrame")
        src_row.pack(fill="x", pady=(2, 6))
        ttk.Label(src_row, text=self.t("audio_src"), style="Panel.TLabel").pack(side="left")
        ttk.Entry(src_row, textvariable=self.audio_src_var, state="readonly").pack(side="left", fill="x", expand=True, padx=(8, 0))

        btns = ttk.Frame(f, style="Panel.TFrame")
        btns.pack(fill="x", pady=(2, 8))
        self.btn_conv_file = ttk.Button(btns, text=self.t("btn_pick_one"), command=self._select_single_audio)
        self.btn_conv_file.pack(side="left")
        self.btn_conv_dir = ttk.Button(btns, text=self.t("btn_pick_dir"), command=self._select_folder_audio)
        self.btn_conv_dir.pack(side="left", padx=8)
        self.btn_build_toc = ttk.Button(btns, text=self.t("btn_build_toc"), command=self._rebuild_picoplayer_toc)
        self.btn_build_toc.pack(side="left", padx=4)
        self.btn_start_conv = ttk.Button(btns, text=self.t("btn_start_conv"), command=self._start_selected_audio, state="disabled")
        self.btn_start_conv.pack(side="right")

        self.audio_prog = ttk.Progressbar(f, mode="determinate")
        self.audio_prog.pack(fill="x", pady=(0, 8))

        self.audio_log = tk.Text(f, bg=BG_DEEP, fg=FG_MAIN, insertbackground=FG_MAIN, relief="flat", height=15, font=("DejaVu Sans Mono", 9), highlightbackground=BORDER_HI, highlightthickness=1)
        self.audio_log.pack(fill="both", expand=True)

    # ------------------------------------------------------------------
    # Tab 4: Forensics (sd-forensic CLI/JSON + Image Hash/Integrity Verifier)
    # ------------------------------------------------------------------
    def _build_forensics_tab(self) -> None:
        f = self.tab_forensics

        if not hasattr(self, "forensics_mode_code"):
            self.forensics_mode_code = "quick"
        if not hasattr(self, "forensics_size_code"):
            self.forensics_size_code = "32"

        mode_map = {
            "quick": self.t("fx_mode_quick"),
            "full": self.t("fx_mode_full"),
            "map": self.t("fx_mode_map"),
        }
        if self.forensics_mode_code not in mode_map:
            self.forensics_mode_code = "quick"
        self._fx_mode_labels = mode_map
        self.forensics_mode_var.set(mode_map[self.forensics_mode_code])

        self._fx_size_map = {
            self.t("fx_size_start"): "start",
            "8 GiB": "8",
            "16 GiB": "16",
            "32 GiB": "32",
            "64 GiB": "64",
            "128 GiB": "128",
            self.t("fx_size_end"): "end",
        }
        if self.forensics_size_code not in self._fx_size_map.values():
            self.forensics_size_code = "32"
        size_label = next(k for k, v in self._fx_size_map.items() if v == self.forensics_size_code)
        self.forensics_size_var.set(size_label)

        if not self.fx_status_var.get():
            self.fx_status_var.set(self.t("fx_status_idle"))
        if not self.img_status_var.get():
            self.img_status_var.set(self.t("vi_wait"))
        bundled_dat = find_bundled_redump_dat()
        if not self.img_dat_path_var.get().strip() and bundled_dat is not None:
            self.img_dat_path_var.set(str(bundled_dat))
        self._refresh_img_dat_note()

        # ---- Card 1: sd-forensic diagnostics (Rust CLI/JSON) ----
        card1 = tk.Frame(f, bg=BG_CARD, highlightbackground=BORDER_HI, highlightthickness=1, padx=12, pady=8)
        card1.pack(fill="x", pady=(0, 8))

        hdr = ttk.Frame(card1, style="Card.TFrame")
        hdr.pack(fill="x")
        ttk.Label(hdr, text=self.t("fx_title"), style="CardBold.TLabel").pack(side="left")
        self.fx_open_btn = ttk.Button(hdr, text=self.t("fx_open_gui"), command=self._open_sd_forensic_gui)
        self.fx_open_btn.pack(side="right", padx=(6, 0))
        self.fx_bin_btn = ttk.Button(hdr, text=self.t("fx_browse_bin"), command=self._choose_fx_binary)
        self.fx_bin_btn.pack(side="right", padx=(6, 0))
        self.fx_bin_lbl = ttk.Label(hdr, text="", style="CardDim.TLabel")
        self.fx_bin_lbl.pack(side="right", padx=(0, 6))
        self._update_fx_bin_label()

        row1 = ttk.Frame(card1, style="Card.TFrame")
        row1.pack(fill="x", pady=(6, 2))
        ttk.Label(row1, text=self.t("fx_target"), style="Card.TLabel").pack(side="left")
        ttk.Entry(row1, textvariable=self.forensics_target_var).pack(side="left", fill="x", expand=True, padx=6)
        ttk.Button(row1, text=self.t("fx_pick_folder"), command=self._choose_fx_target).pack(side="left", padx=(0, 10))
        ttk.Label(row1, text=self.t("fx_mode"), style="Card.TLabel").pack(side="left")
        self.fx_mode_cb = ttk.Combobox(
            row1, textvariable=self.forensics_mode_var,
            values=[mode_map["quick"], mode_map["full"], mode_map["map"]],
            width=15, state="readonly",
        )
        self.fx_mode_cb.pack(side="left", padx=6)
        self.fx_mode_cb.bind("<<ComboboxSelected>>", self._on_fx_mode_change)
        ttk.Label(row1, text=self.t("fx_quick_size"), style="Card.TLabel").pack(side="left", padx=(6, 0))
        self.fx_size_cb = ttk.Combobox(
            row1, textvariable=self.forensics_size_var,
            values=list(self._fx_size_map.keys()), width=15, state="readonly",
        )
        self.fx_size_cb.pack(side="left", padx=6)
        self.fx_size_cb.bind("<<ComboboxSelected>>", self._on_fx_size_change)
        self._on_fx_mode_change()

        row2 = ttk.Frame(card1, style="Card.TFrame")
        row2.pack(fill="x", pady=(2, 0))
        ttk.Checkbutton(
            row2, text=self.t("fx_pre_clean"), variable=self.forensics_pre_clean_var,
            style="Card.TCheckbutton",
        ).pack(side="left")
        ttk.Checkbutton(
            row2, text=self.t("fx_delete_after"), variable=self.forensics_delete_after_var,
            style="Card.TCheckbutton",
        ).pack(side="left", padx=(14, 0))

        ttk.Label(
            card1, text=self.t("fx_warn"), style="CardDim.TLabel", wraplength=900, justify="left",
        ).pack(anchor="w", pady=(3, 4))

        row3 = ttk.Frame(card1, style="Card.TFrame")
        row3.pack(fill="x", pady=(0, 4))
        self.fx_start_btn = ttk.Button(row3, text=self.t("fx_start"), command=self._start_sd_forensics)
        self.fx_start_btn.pack(side="left")
        self.fx_abort_btn = ttk.Button(row3, text=self.t("fx_abort"), command=self._abort_sd_forensics)
        self.fx_abort_btn.pack(side="left", padx=6)
        self.fx_save_btn = ttk.Button(row3, text=self.t("fx_save_report"), command=self._save_fx_report)
        self.fx_save_btn.pack(side="left", padx=6)
        self.fx_prog = ttk.Progressbar(row3, mode="determinate", maximum=1000)
        self.fx_prog.pack(side="left", fill="x", expand=True, padx=(10, 6))
        ttk.Label(row3, textvariable=self.fx_status_var, style="CardDim.TLabel").pack(side="left")

        self.fx_result_lbl = tk.Label(
            card1, textvariable=self.fx_result_var, bg=BG_CARD, fg=FG_MAIN,
            justify="left", anchor="w", wraplength=920, font=("DejaVu Sans", 9),
        )
        self.fx_result_lbl.pack(fill="x", pady=(0, 4))

        log_wrap = ttk.Frame(card1, style="Card.TFrame")
        log_wrap.pack(fill="x")
        self.forensics_log = tk.Text(
            log_wrap, bg=BG_DEEP, fg=FG_MAIN, insertbackground=FG_MAIN, relief="flat",
            height=5, font=("DejaVu Sans Mono", 9), highlightbackground=BORDER_HI,
            highlightthickness=1, state="disabled", wrap="word",
        )
        fx_sb = ttk.Scrollbar(log_wrap, orient="vertical", command=self.forensics_log.yview)
        self.forensics_log.configure(yscrollcommand=fx_sb.set)
        self.forensics_log.pack(side="left", fill="both", expand=True)
        fx_sb.pack(side="right", fill="y")
        self.forensics_log.tag_configure("info", foreground=FG_MAIN)
        self.forensics_log.tag_configure("ok", foreground=STATUS_OK)
        self.forensics_log.tag_configure("warn", foreground=STATUS_WARN)
        self.forensics_log.tag_configure("error", foreground=STATUS_BAD)
        self._render_fx_log()

        # ---- Card 2: Image Verifier add-in (Hash / Integrity) ----
        card2 = tk.Frame(f, bg=BG_CARD, highlightbackground=BORDER_HI, highlightthickness=1, padx=12, pady=8)
        card2.pack(fill="both", expand=True)

        hdr2 = ttk.Frame(card2, style="Card.TFrame")
        hdr2.pack(fill="x")
        ttk.Label(hdr2, text=self.t("vi_title"), style="CardBold.TLabel").pack(side="left")
        ttk.Label(hdr2, text=self.t("vi_sd"), style="CardDim.TLabel").pack(side="left", padx=(12, 4))
        ttk.Label(hdr2, textvariable=self.img_sd_var, style="Card.TLabel").pack(side="left")

        self.use_custom_dat_var = tk.BooleanVar(value=False)
        ttk.Checkbutton(
            card2,
            text="Usar outra base (.dat)",
            variable=self.use_custom_dat_var,
            command=self._toggle_custom_dat,
        ).pack(anchor="w", pady=(6, 2))

        self.custom_dat_row = ttk.Frame(card2, style="Card.TFrame")
        ttk.Entry(self.custom_dat_row, textvariable=self.img_dat_path_var).pack(side="left", fill="x", expand=True, padx=(0, 6))
        ttk.Button(self.custom_dat_row, text=self.t("vi_pick_dat"), command=self._choose_img_dat).pack(side="left", padx=(0, 4))
        ttk.Button(self.custom_dat_row, text=self.t("vi_clear_dat"), command=self._clear_img_dat).pack(side="left")

        rowa = ttk.Frame(card2, style="Card.TFrame")
        rowa.pack(fill="x", pady=(4, 4))
        self.img_start_btn = ttk.Button(rowa, text=self.t("vi_start"), command=self._start_image_verification)
        self.img_start_btn.pack(side="left")
        self.img_cancel_btn = ttk.Button(rowa, text=self.t("vi_cancel"), command=self._cancel_image_verification)
        self.img_cancel_btn.pack(side="left", padx=6)
        ttk.Label(rowa, text="Filtro:", style="Card.TLabel").pack(side="left", padx=(8, 4))
        img_filter_cb = ttk.Combobox(rowa, textvariable=self.img_filter_var, values=("Todos", "Apenas Erros", "Erros e Avisos", "Apenas OK"), state="readonly", width=15)
        img_filter_cb.pack(side="left", padx=(0, 10))
        img_filter_cb.bind("<<ComboboxSelected>>", lambda _e: self._refresh_img_tree())
        ttk.Checkbutton(rowa, text="Agrupar por jogo", variable=self.img_group_by_game_var, command=self._refresh_img_tree).pack(side="left")

        rowp = ttk.Frame(card2, style="Card.TFrame")
        rowp.pack(fill="x", pady=(0, 6))
        ttk.Label(rowp, textvariable=self.img_status_var, style="CardDim.TLabel").pack(side="top", anchor="w")
        self.img_prog = ttk.Progressbar(rowp, mode="determinate", maximum=1000)
        self.img_prog.pack(side="top", fill="x", expand=True, pady=(2, 0))

        tree_wrap = ttk.Frame(card2, style="Card.TFrame")
        tree_wrap.pack(fill="both", expand=True)
        cols = ("file", "kind", "size", "crc32", "md5", "sha1", "status", "details")
        self.img_tree = ttk.Treeview(tree_wrap, columns=cols, show="headings", height=5)
        heads = {
            "file": (self.t("vi_col_file"), 190, "w"),
            "kind": (self.t("vi_col_kind"), 48, "center"),
            "size": (self.t("vi_col_size"), 78, "e"),
            "crc32": (self.t("vi_col_crc"), 84, "center"),
            "md5": (self.t("vi_col_md5"), 120, "center"),
            "sha1": (self.t("vi_col_sha1"), 130, "center"),
            "status": (self.t("vi_col_status"), 175, "w"),
            "details": (self.t("vi_col_details"), 260, "w"),
        }
        for c, (text, width, anchor) in heads.items():
            self.img_tree.heading(c, text=text)
            self.img_tree.column(c, width=width, minwidth=40, anchor=anchor, stretch=False)
        self.img_tree.tag_configure("ok", foreground=STATUS_OK)
        self.img_tree.tag_configure("warn", foreground=STATUS_WARN)
        self.img_tree.tag_configure("bad", foreground=STATUS_BAD)
        ysb = ttk.Scrollbar(tree_wrap, orient="vertical", command=self.img_tree.yview)
        xsb = ttk.Scrollbar(tree_wrap, orient="horizontal", command=self.img_tree.xview)
        self.img_tree.configure(yscrollcommand=ysb.set, xscrollcommand=xsb.set)
        self.img_tree.grid(row=0, column=0, sticky="nsew")
        ysb.grid(row=0, column=1, sticky="ns")
        xsb.grid(row=1, column=0, sticky="ew")
        tree_wrap.rowconfigure(0, weight=1)
        tree_wrap.columnconfigure(0, weight=1)

        for res in self.img_results:
            self._insert_img_result_ui(res)

        # Sync widget states with any running job (e.g. after language rebuild)
        if self.forensics_running:
            self.fx_start_btn.configure(state="disabled")
            self.fx_bin_btn.configure(state="disabled")
            self.fx_open_btn.configure(state="disabled")
        else:
            self.fx_abort_btn.configure(state="disabled")
        if self.forensics_report is None:
            self.fx_save_btn.configure(state="disabled")
        if self.img_verify_running:
            self.img_start_btn.configure(state="disabled")
            self.img_cancel_btn.configure(state="normal")
        else:
            self.img_cancel_btn.configure(state="disabled")
        if self.fx_progress_pct:
            self.fx_prog.configure(value=int(max(0.0, min(1.0, self.fx_progress_pct)) * 1000))

    # ------------------------------------------------------------------
    # Drive Selection & DB
    # ------------------------------------------------------------------
    def _refresh_drives(self) -> None:
        include_fixed = self.show_fixed_var.get()
        drives = list_storage_drives(include_fixed=include_fixed)
        self.drive_map = {lbl: path for path, lbl in drives}
        labels = [lbl for _, lbl in drives]
        self.drive_combo["values"] = labels
        self.btn_browse_sd.configure(state="normal" if include_fixed else "disabled")

        if self.sd_path and str(self.sd_path) in self.drive_map.values():
            for lbl, p in self.drive_map.items():
                if p == str(self.sd_path):
                    self.drive_var.set(lbl)
                    break
        elif labels:
            self.drive_var.set(labels[0])
            self._set_sd_path(Path(self.drive_map[labels[0]]))
        else:
            self.drive_var.set("(Nenhum drive removível)" if self.app_lang == "pt" else "(No removable drive)")
            self.sd_path = None
            if getattr(self, "img_sd_var", None) is not None:
                self.img_sd_var.set("")

    def _on_toggle_fixed(self) -> None:
        self._refresh_drives()

    def _on_drive_selected(self, _evt=None) -> None:
        lbl = self.drive_var.get()
        if lbl in self.drive_map:
            self._set_sd_path(Path(self.drive_map[lbl]))

    def _choose_sd_folder(self) -> None:
        d = filedialog.askdirectory(title="Selecione a pasta do SD / destino")
        if d:
            p = Path(d)
            lbl = f"[Pasta] {p}"
            self.drive_map[lbl] = d
            vals = list(self.drive_combo["values"])
            if lbl not in vals:
                vals.append(lbl)
                self.drive_combo["values"] = vals
            self.drive_var.set(lbl)
            self._set_sd_path(p)

    def _set_sd_path(self, p: Path) -> None:
        self.sd_path = p
        if getattr(self, "img_sd_var", None) is not None:
            self.img_sd_var.set(str(p))
        if getattr(self, "forensics_target_var", None) is not None and not getattr(self, "forensics_running", False):
            self.forensics_target_var.set(str(p))
        self.cfg = load_config_ini(p)
        self._refresh_config_ui()
        self._reload_game_list()

    def _make_uac_shield_icon(self):
        if Image is None or ImageDraw is None or ImageTk is None:
            return None
        im = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
        d = ImageDraw.Draw(im)
        shield = [(2, 1), (8, 0), (14, 1), (14, 8), (8, 15), (2, 8)]
        d.polygon(shield, fill=(240, 190, 48, 255), outline=(255, 255, 255, 230))
        d.polygon([(8, 1), (13, 2), (13, 8), (8, 8)], fill=(45, 115, 225, 255))
        d.polygon([(3, 8), (8, 8), (8, 14)], fill=(45, 115, 225, 255))
        return ImageTk.PhotoImage(im)

    def _open_format_sd_dialog(self) -> None:
        if self.busy:
            return
        disks = sd_format.list_removable_sd_devices()
        dlg = tk.Toplevel(self)
        dlg.title(self.t("fmt_title"))
        dlg.configure(bg=BG_PANEL)
        dlg.transient(self)
        dlg.grab_set()
        dlg.resizable(False, False)

        ttk.Label(dlg, text=self.t("fmt_desc"), style="Panel.TLabel", justify="left").pack(
            padx=16, pady=(14, 10), anchor="w"
        )

        disk_var = tk.StringVar()
        disk_map: Dict[str, sd_format.RemovableDisk] = {}
        combo = ttk.Combobox(dlg, textvariable=disk_var, state="readonly", width=56)
        combo.pack(padx=16, pady=(0, 8), fill="x")

        fs_row = ttk.Frame(dlg, style="Panel.TFrame")
        fs_row.pack(fill="x", padx=16, pady=(0, 8))
        ttk.Label(fs_row, text=self.t("fmt_fs_label"), style="Panel.TLabel").pack(side="left", padx=(0, 8))
        fs_exfat_lbl = self.t("fmt_fs_exfat")
        fs_fat32_lbl = self.t("fmt_fs_fat32")
        fs_var = tk.StringVar(value=fs_exfat_lbl)
        fs_combo = ttk.Combobox(
            fs_row,
            textvariable=fs_var,
            values=[fs_exfat_lbl, fs_fat32_lbl],
            state="readonly",
            width=24,
        )
        fs_combo.pack(side="left")

        spec_var = tk.StringVar(value="")
        ttk.Label(dlg, textvariable=spec_var, style="Dim.TLabel").pack(padx=16, pady=(0, 6), anchor="w")

        warn_var = tk.StringVar(value="")
        warn_lbl = ttk.Label(dlg, textvariable=warn_var, style="Panel.TLabel", foreground="#F2B84B", justify="left")
        warn_lbl.pack(padx=16, pady=(0, 6), anchor="w")

        def current_fs_type() -> str:
            return "exfat" if fs_var.get() == fs_exfat_lbl else "fat32"

        def refresh_exfat_warning() -> Tuple[bool, str]:
            if sys.platform.startswith("linux") and current_fs_type() == "exfat":
                ok_exfat, info = sd_format.check_linux_exfat_support()
                if not ok_exfat:
                    warn_var.set(self.t("fmt_exfat_missing").format(cmd=info))
                    return False, info
            warn_var.set("")
            return True, ""

        def populate() -> None:
            nonlocal disks
            disks = sd_format.list_removable_sd_devices()
            disk_map.clear()
            names = []
            for dsk in disks:
                disp = dsk.display_name
                disk_map[disp] = dsk
                names.append(disp)
            combo["values"] = names
            if names:
                disk_var.set(names[0])
                on_sel()
            else:
                disk_var.set(self.t("fmt_no_disk"))
                spec_var.set("")
                refresh_exfat_warning()

        def on_sel(_e=None) -> None:
            dsk = disk_map.get(disk_var.get())
            fs_lbl = "exFAT" if current_fs_type() == "exfat" else "FAT32"
            if dsk:
                cl = sd_format.recommend_cluster_kb(dsk.size_bytes)
                spec_var.set(f"{fs_lbl}  •  {cl} KB/cluster  •  MBR  •  4 MiB  •  PICOSTATION")
            else:
                spec_var.set("")
            refresh_exfat_warning()

        combo.bind("<<ComboboxSelected>>", on_sel)
        fs_combo.bind("<<ComboboxSelected>>", on_sel)
        populate()

        btns = ttk.Frame(dlg, style="Panel.TFrame")
        btns.pack(fill="x", padx=16, pady=(6, 14))

        def start_fmt() -> None:
            dsk = disk_map.get(disk_var.get())
            if not dsk:
                messagebox.showwarning(self.t("fmt_title"), self.t("fmt_no_disk"), parent=dlg)
                return
            fs_sel = current_fs_type()
            ok_exfat, info_cmd = refresh_exfat_warning()
            if not ok_exfat:
                messagebox.showwarning(
                    self.t("fmt_title"),
                    self.t("fmt_exfat_missing").format(cmd=info_cmd),
                    parent=dlg,
                )
                return
            if not messagebox.askyesno(
                self.t("fmt_confirm_title"),
                self.t("fmt_confirm_body").format(disk=dsk.display_name),
                icon="warning",
                parent=dlg,
            ):
                return
            btn_go.configure(state="disabled")
            btn_cancel.configure(state="disabled")
            spec_var.set(self.t("fmt_running"))
            self.busy = True

            def worker() -> None:
                ok, msg = sd_format.format_sd_for_picostation(dsk, label="PICOSTATION", fs_type=fs_sel)

                def done() -> None:
                    self.busy = False
                    if ok:
                        messagebox.showinfo(self.t("fmt_ok"), msg, parent=dlg)
                        dlg.destroy()
                        self._refresh_drives()
                    else:
                        btn_go.configure(state="normal")
                        btn_cancel.configure(state="normal")
                        on_sel()
                        messagebox.showerror(self.t("fmt_err"), msg, parent=dlg)

                self.after(0, done)

            threading.Thread(target=worker, daemon=True).start()

        btn_cancel = ttk.Button(btns, text=self.t("fmt_cancel"), command=dlg.destroy)
        btn_cancel.pack(side="right", padx=(8, 0))
        fmt_kw = {"image": self._shield_icon, "compound": "left"} if self._shield_icon else {}
        btn_go = ttk.Button(btns, text=self.t("fmt_start"), command=start_fmt, **fmt_kw)
        btn_go.pack(side="right")
        ttk.Button(btns, text=self.t("refresh"), width=3, command=populate).pack(side="left")

    def _choose_db(self) -> None:
        d = filedialog.askdirectory(title="Selecione a pasta com covers/, cht/ e lsd/")
        if d:
            self.db_var.set(d)

    def _require_sd(self) -> Optional[Path]:
        if not self.sd_path or not self.sd_path.is_dir():
            messagebox.showwarning("SD Card", self.t("warn_sd"))
            return None
        return self.sd_path

    # ------------------------------------------------------------------
    # Covers Tab Actions
    # ------------------------------------------------------------------
    def _reload_game_list(self) -> None:
        if not self.sd_path or not self.sd_path.is_dir():
            return
        self.games_status.configure(text="Escaneando jogos..." if self.app_lang == "pt" else "Scanning games...")

        def worker() -> None:
            items = list_sd_games(self.sd_path)
            def _fill() -> None:
                self.games = items
                self.tree.delete(*self.tree.get_children())
                for i, g in enumerate(items):
                    cov_mark = "✓" if (g.has_cue_cov or g.has_folder_cov) else "—"
                    self.tree.insert("", "end", iid=str(i), values=(
                        g.rel_path, g.game_id, cov_mark,
                        "✓" if g.has_cht else "—",
                        "✓" if g.has_lsd else "—",
                    ))
                self.games_status.configure(text=f"{len(items)} jogos encontrados.")
            self.after(0, _fill)

        threading.Thread(target=worker, daemon=True).start()

    def _on_game_select(self, _evt=None) -> None:
        sel = self.tree.selection()
        if not sel:
            return
        idx = int(sel[0])
        if idx < 0 or idx >= len(self.games):
            return
        g = self.games[idx]
        self.selected_game = g
        self.sel_title_lbl.configure(text=g.cue_path.stem)
        self.sel_id_lbl.configure(text=g.game_id)
        self._update_cover_preview(g)

    def _update_cover_preview(self, g: GameEntry) -> None:
        # 1) Folder Cover preview (<Folder>.cov)
        self.cov_folder_canvas.delete("all")
        folder_cov = (g.cue_path.parent.parent / f"{g.folder_name}.cov") if g.folder_name else g.cue_path.with_suffix(".cov")
        ppm_f = decode_cov_to_ppm(folder_cov, background=BG_DEEP_RGB)
        if ppm_f is not None:
            self._cov_photo_folder = tk.PhotoImage(data=ppm_f)
            self.cov_folder_canvas.create_image(0, 0, anchor="nw", image=self._cov_photo_folder)
        else:
            self._cov_photo_folder = None
            self.cov_folder_canvas.create_text(64, 64, text=self.t("no_cover"), fill=FG_DIM, justify="center", font=("DejaVu Sans", 8))

        # 2) Disc Cover preview (<Game>.cov)
        self.cov_disc_canvas.delete("all")
        disc_cov = g.cue_path.with_suffix(".cov")
        ppm_d = decode_cov_to_ppm(disc_cov, background=BG_DEEP_RGB)
        if ppm_d is not None:
            self._cov_photo_disc = tk.PhotoImage(data=ppm_d)
            self.cov_disc_canvas.create_image(0, 0, anchor="nw", image=self._cov_photo_disc)
        else:
            self._cov_photo_disc = None
            self.cov_disc_canvas.create_text(64, 64, text=self.t("no_cover"), fill=FG_DIM, justify="center", font=("DejaVu Sans", 8))

    def _assign_custom_cover(self, for_folder: bool) -> None:
        sd = self._require_sd()
        if not sd:
            return
        if not self.selected_game:
            messagebox.showinfo("Capas", self.t("warn_sel"))
            return
        src = filedialog.askopenfilename(title="Escolha uma imagem (PNG/JPG)", filetypes=[("Imagens", "*.png *.jpg *.jpeg *.bmp *.webp")])
        if not src:
            return
        g = self.selected_game
        if for_folder:
            if g.cue_path.parent == sd:
                dst = g.cue_path.with_suffix(".cov")
            else:
                dst = g.cue_path.parent.parent / f"{g.cue_path.parent.name}.cov"
        else:
            dst = g.cue_path.with_suffix(".cov")
        try:
            convert_image_to_cov(Path(src), dst)
            copied_db = ""
            if self.copy_cov_to_db_var.get() and g.game_id and g.game_id != "—":
                db_s = self.db_var.get().strip()
                if db_s:
                    covers_dir = Path(db_s) / "covers"
                    if covers_dir.is_dir():
                        style = (
                            (self.folder_cov_style_var.get().strip() or "default")
                            if for_folder
                            else (self.cov_style_var.get().strip() or "cd")
                        )
                        style_dir = covers_dir / style
                        style_dir.mkdir(parents=True, exist_ok=True)
                        db_cov = style_dir / f"{g.game_id}.cov"
                        shutil.copy2(dst, db_cov)
                        copied_db = f"\nDatabase ({style}): {db_cov.name}"
            if for_folder:
                g.has_folder_cov = True
            else:
                g.has_cue_cov = True
            self._update_cover_preview(g)
            self._reload_game_list()
            messagebox.showinfo("OK", f"{self.t('saved_ok')}\n{dst.name}{copied_db}")
        except Exception as e:
            messagebox.showerror("Erro", str(e))

    def _run_sd_scan(self) -> None:
        if self.busy:
            return
        sd = self._require_sd()
        if not sd:
            return
        db_s = self.db_var.get().strip()
        db_path: Optional[Path] = Path(db_s) if db_s else None
        has_db_dir = bool(db_path and (db_path / "covers").is_dir())
        if not has_db_dir and not self.copy_cht_var.get():
            messagebox.showwarning("Banco", self.t("warn_db"))
            return
        if db_path is not None and not db_path.is_dir():
            db_path = None

        self.busy = True
        self.btn_scan.configure(state="disabled")
        self.games_prog["value"] = 0

        def worker() -> None:
            try:
                stats = scan_and_populate_sd(
                    sd_root=sd,
                    db_root=db_path,
                    cover_style=self.cov_style_var.get(),
                    folder_cover_style=self.folder_cov_style_var.get(),
                    apply_folder_covers=self.apply_folders_var.get(),
                    copy_cheats=self.copy_cht_var.get(),
                    copy_lsd=self.copy_lsd_var.get(),
                    overwrite=self.overwrite_var.get(),
                    log=lambda m: self.after(0, lambda msg=m: self.games_status.configure(text=msg)),
                    progress=lambda cur, tot: self.after(0, lambda: self.games_prog.configure(maximum=tot, value=cur)),
                )
                msg = (
                    f"Concluído! CUEs: {stats.cues_found} | Capas: {stats.covers_copied} | "
                    f"Pastas: {stats.folder_covers_copied} | CHT: {stats.cheats_copied} | LSD: {stats.lsds_copied}"
                )
                self.after(0, lambda: self.games_status.configure(text=msg))
                self.after(0, self._reload_game_list)
            finally:
                self.busy = False
                self.after(0, lambda: self.btn_scan.configure(state="normal"))

        threading.Thread(target=worker, daemon=True).start()

    # ------------------------------------------------------------------
    # Settings Tab Actions
    # ------------------------------------------------------------------
    def _on_app_lang_change(self, _evt=None) -> None:
        new_lang = "en" if self.app_lang_var.get() == "English" else "pt"
        if new_lang != self.app_lang:
            self.app_lang = new_lang
            cur_tab = self.nb.index("current")
            self._build_ui()
            self._refresh_drives()
            self._refresh_config_ui()
            self.nb.select(cur_tab)

    def _pick_color(self, key: str) -> None:
        cur = "#" + self.color_vars[key].get()
        _, hx = colorchooser.askcolor(color=cur, title=f"Color ({key})")
        if hx:
            self.color_vars[key].set(hx.lstrip("#").upper())
            self._draw_preview()

    def _apply_preset(self, preset: dict) -> None:
        for k in ("filelist", "frame", "cursor", "text"):
            if k in preset:
                self.color_vars[k].set(preset[k])
        self._draw_preview()

    def _on_menu_theme_selected(self, _evt=None) -> None:
        theme = self.menu_theme_var.get()
        presets = {
            "PlayStation": PU20_PRESET,
            "PSone": {"filelist": "D8D8D8", "frame": "808080", "cursor": "505050", "text": "181818"},
            "Midnight": {"filelist": "0C1024", "frame": "283878", "cursor": "3850B0", "text": "E8EEFF"},
            "OLED": {"filelist": "000000", "frame": "303030", "cursor": "204080", "text": "FFFFFF"},
        }
        if theme in presets:
            self._apply_preset(presets[theme])

    def _on_btn_layout_selected(self, _evt=None) -> None:
        if "Ásia" in self.btn_layout_var.get():
            self.open_btn_var.set("O")
            self.back_btn_var.set("X")
        else:
            self.open_btn_var.set("X")
            self.back_btn_var.set("O")

    def _toggle_custom_dat(self) -> None:
        if self.use_custom_dat_var.get():
            self.custom_dat_row.pack(fill="x", pady=(2, 4))
        else:
            self.custom_dat_row.pack_forget()
            self._clear_img_dat()

    def _refresh_config_ui(self) -> None:
        for k, var in self.color_vars.items():
            var.set(getattr(self.cfg, k))
        self.lang_var.set(next((n for i, n in LANGUAGES if i == self.cfg.lang), LANGUAGES[0][1]))
        self.style_var.set(self.t("style_1") if self.cfg.style == 1 else self.t("style_0"))
        self.open_btn_var.set(next((n for i, n in BUTTON_OPTIONS if i == self.cfg.actopen), BUTTON_OPTIONS[0][1]))
        self.back_btn_var.set(next((n for i, n in BUTTON_OPTIONS if i == self.cfg.actback), BUTTON_OPTIONS[1][1]))
        if hasattr(self, "btn_layout_var"):
            self.btn_layout_var.set(
                "Ásia (○ Abrir / × Voltar)" if self.cfg.actopen == "O" else "Ocidente (× Abrir / ○ Voltar)"
            )
        ss_opts = list(self._ss_options)
        matched_ss = next((n for s, n in ss_opts if s == self.cfg.screensaver), None)
        if matched_ss is None:
            custom_lbl = (f"{self.cfg.screensaver}s (Personalizado)"
                          if self.app_lang == "pt" else f"{self.cfg.screensaver}s (Custom)")
            ss_opts.append((self.cfg.screensaver, custom_lbl))
            matched_ss = custom_lbl
        self._active_ss_options = ss_opts
        self.cb_screensaver.configure(values=[n for _, n in ss_opts])
        self.screensaver_var.set(matched_ss)
        as_val = getattr(self.cfg, "autostart", 0)
        self.autostart_var.set(next((n for s, n in self._as_options if s == as_val), self._as_options[0][1]))
        pp_val = getattr(self.cfg, "ppskin", 0)
        self.ppskin_var.set(next((s_lbl for idx, s_lbl in self._ppskin_options if idx == pp_val), self._ppskin_options[0][1]))
        self.wp_var.set(bool(self.cfg.wallpaper))
        self._draw_preview()

    def _draw_preview(self) -> None:
        c = self.preview
        c.delete("all")
        cols: Dict[str, str] = {}
        for k, var in self.color_vars.items():
            hx = var.get().strip().lstrip("#").upper()
            if len(hx) != 6 or not all(ch in "0123456789ABCDEF" for ch in hx):
                hx = "FFFFFF"
            cols[k] = "#" + hx
            self.color_swatches[k].configure(bg="#" + hx)

        # Fixed PU-20 concentric-rings background!
        c.configure(bg="#060820")
        for r, shade in [(150, "#0C103A"), (120, "#151B58"), (90, "#202A7A"), (60, "#2F3DA6"), (32, "#4656D4"), (14, "#6878FF")]:
            c.create_oval(160 - r, 120 - r, 160 + r, 120 + r, fill=shade, outline="")

        c.create_rectangle(9, 15, 181, 210, fill=cols["filelist"], outline=cols["frame"], width=2)
        c.create_rectangle(10, 29, 180, 42, fill=cols["cursor"], outline="")
        for i, name in enumerate(["Resident Evil 2", "Resident Evil 3", "Tomb Raider", "PaRappa the Rapper"]):
            c.create_text(17, 23 + i * 14, text=name, anchor="w", fill="#040410", font=("DejaVu Sans", 8))
            c.create_text(16, 22 + i * 14, text=name, anchor="w", fill=cols["text"], font=("DejaVu Sans", 8))
        c.create_rectangle(192, 78, 310, 196, fill="#111538", outline=cols["frame"], width=1)
        c.create_text(251, 137, text="CAPA\n128×128", fill=FG_DIM, font=("DejaVu Sans", 9), justify="center")
        c.create_text(14, 224, text="× Abrir   SELECT Créditos", anchor="w", fill=cols["text"], font=("DejaVu Sans", 8))
        c.create_text(312, 224, text="□ PicoPlayer", anchor="e", fill=cols["text"], font=("DejaVu Sans", 8, "bold"))

    def _save_cfg(self) -> None:
        sd = self._require_sd()
        if not sd:
            return
        for k, var in self.color_vars.items():
            val = var.get().strip().lstrip("#").upper()
            if len(val) != 6 or any(c not in "0123456789ABCDEF" for c in val):
                messagebox.showerror("Erro", f"Cor inválida para '{k}': '{var.get()}' (esperado hex de 6 dígitos, ex. 080828)")
                return
            setattr(self.cfg, k, val)
        self.cfg.lang = next((i for i, n in LANGUAGES if n == self.lang_var.get()), 8)
        self.cfg.style = 1 if self.style_var.get().startswith("1") else 0
        self.cfg.actopen = next((i for i, n in BUTTON_OPTIONS if n == self.open_btn_var.get()), 14)
        self.cfg.actback = next((i for i, n in BUTTON_OPTIONS if n == self.back_btn_var.get()), 13)
        ss_list = getattr(self, "_active_ss_options", self._ss_options)
        self.cfg.screensaver = next((s for s, n in ss_list if n == self.screensaver_var.get()), self.cfg.screensaver)
        self.cfg.autostart = next((s for s, n in self._as_options if n == self.autostart_var.get()), 0)
        self.cfg.ppskin = next((idx for idx, n in self._ppskin_options if n == self.ppskin_var.get()), 0)
        self.cfg.wallpaper = 1 if self.wp_var.get() else 0
        # PicoStation Release 2.4 hybrid-save keys (optional UI vars; preserve loaded values).
        self.cfg.theme = getattr(self.cfg, "theme", 0)
        self.cfg.opt_overclock = int(getattr(self, "opt_overclock_var", None).get()) if getattr(self, "opt_overclock_var", None) is not None else getattr(self.cfg, "opt_overclock", 1)
        self.cfg.opt_edc = int(getattr(self, "opt_edc_var", None).get()) if getattr(self, "opt_edc_var", None) is not None else getattr(self.cfg, "opt_edc", 1)
        self.cfg.opt_bootsector = int(getattr(self, "opt_bootsector_var", None).get()) if getattr(self, "opt_bootsector_var", None) is not None else getattr(self.cfg, "opt_bootsector", 1)
        self.cfg.save_target = getattr(self, "save_target_var", None).get() if getattr(self, "save_target_var", None) is not None else getattr(self.cfg, "save_target", 0)
        # rev is read + incremented inside save_config_ini; never reset it.
        try:
            p = save_config_ini(sd, self.cfg)
            self._draw_preview()
            messagebox.showinfo("OK", f"{self.t('saved_ok')}\n{p}")
        except Exception as e:
            messagebox.showerror("Erro", str(e))

    def _convert_wallpaper(self) -> None:
        sd = self._require_sd()
        if not sd:
            return
        src = filedialog.askopenfilename(title="Wallpaper (PNG/JPG)", filetypes=[("Imagens", "*.png *.jpg *.jpeg *.bmp *.webp")])
        if not src:
            return
        try:
            dst = sd / "background.raw"
            convert_image_to_wallpaper(Path(src), dst)
            self.wp_var.set(True)
            messagebox.showinfo("OK", f"{self.t('saved_ok')}\n{dst}")
        except Exception as e:
            messagebox.showerror("Erro", str(e))

    # ------------------------------------------------------------------
    # PicoPlayer Tab Actions
    # ------------------------------------------------------------------
    def _log_audio(self, msg: str) -> None:
        def _append() -> None:
            self.audio_log.insert("end", msg + "\n")
            self.audio_log.see("end")
        self.after(0, _append)

    def _selected_audio_profile(self) -> str:
        s = self.audio_profile_var.get()
        if s.startswith("VBR"):
            return "mp3_v0"
        if s.startswith("WAV"):
            return "wav_cd"
        return "mp3_320"

    def _select_single_audio(self) -> None:
        src = filedialog.askopenfilename(
            title="Selecione 1 arquivo de áudio",
            filetypes=[("Áudio", "*.mp3 *.wav *.flac *.ogg *.m4a *.opus *.aac *.wma *.aiff")],
        )
        if not src:
            return
        p = Path(src)
        self.pending_audio_files = [p]
        self.audio_src_var.set(f"{p}  (1 faixa)")
        self.btn_start_conv.configure(state="normal")

    def _select_folder_audio(self) -> None:
        d = filedialog.askdirectory(title="Selecione a pasta de músicas (lote)")
        if not d:
            return
        files = sorted(
            p for p in Path(d).rglob("*")
            if p.is_file() and p.suffix.lower() in AUDIO_EXTS and not p.name.startswith(".")
        )
        if not files:
            self.pending_audio_files = []
            self.audio_src_var.set(self.t("audio_src_none"))
            self.btn_start_conv.configure(state="disabled")
            messagebox.showinfo("PicoPlayer", "Nenhum arquivo de áudio encontrado.")
            return
        self.pending_audio_files = files
        unit = "faixa" if len(files) == 1 else "faixas"
        self.audio_src_var.set(f"{d}  ({len(files)} {unit})")
        self.btn_start_conv.configure(state="normal")

    def _start_selected_audio(self) -> None:
        if not self.pending_audio_files:
            messagebox.showwarning("PicoPlayer", self.t("warn_audio_src"))
            return
        self._start_audio_batch(list(self.pending_audio_files))

    def _start_audio_batch(self, files: List[Path]) -> None:
        if self.busy:
            return
        sd = self._require_sd()
        if not sd:
            return

        self.busy = True
        self.btn_conv_file.configure(state="disabled")
        self.btn_conv_dir.configure(state="disabled")
        self.btn_build_toc.configure(state="disabled")
        self.btn_start_conv.configure(state="disabled")
        self.audio_log.delete("1.0", "end")
        self.audio_prog.configure(maximum=len(files), value=0)
        profile = self._selected_audio_profile()
        auto_id3 = self.auto_id3_var.get()

        def worker() -> None:
            ok_cnt = 0
            err_cnt = 0
            used_dests: set[str] = set()
            self._log_audio(f"Convertendo {len(files)} faixa(s) [{profile}] → {sd / 'PicoPlayer'}")
            for i, src in enumerate(files, 1):
                self._log_audio(f"[{i}/{len(files)}] {src.name}...")
                try:
                    dst = convert_audio_for_picoplayer(
                        src, sd, profile=profile, auto_tag_online=auto_id3,
                        log=self._log_audio, used_dests=used_dests,
                    )
                    mb = dst.stat().st_size / (1024 * 1024)
                    self._log_audio(f"  [OK] {dst.name} ({mb:.2f} MB)")
                    ok_cnt += 1
                except Exception as e:
                    self._log_audio(f"  [ERRO] {e}")
                    err_cnt += 1
                self.after(0, lambda v=i: self.audio_prog.configure(value=v))
            try:
                build_picoplayer_index(sd, log=self._log_audio)
            except Exception as e:
                self._log_audio(f"  [AVISO TOC] {e}")
            self._log_audio(f"\nConcluído! Convertidos: {ok_cnt} | Erros: {err_cnt}")
            self.busy = False
            self.after(0, lambda: (
                self.btn_conv_file.configure(state="normal"),
                self.btn_conv_dir.configure(state="normal"),
                self.btn_build_toc.configure(state="normal"),
                self.btn_start_conv.configure(state="normal" if self.pending_audio_files else "disabled"),
            ))

        threading.Thread(target=worker, daemon=True).start()

    def _rebuild_picoplayer_toc(self) -> None:
        if self.busy:
            return
        sd = self._require_sd()
        if not sd:
            return
        self.busy = True
        self.btn_conv_file.configure(state="disabled")
        self.btn_conv_dir.configure(state="disabled")
        self.btn_build_toc.configure(state="disabled")
        self.btn_start_conv.configure(state="disabled")
        self.audio_log.delete("1.0", "end")
        self._log_audio(f"Indexando {sd / 'PicoPlayer'} → index.pp...")

        def worker() -> None:
            try:
                _, count = build_picoplayer_index(sd, log=self._log_audio)
                self._log_audio(f"\nPronto! {count} faixa(s) no TOC rápido do PicoPlayer.")
            except Exception as e:
                self._log_audio(f"[ERRO] {e}")
            finally:
                self.busy = False
                self.after(0, lambda: (
                    self.btn_conv_file.configure(state="normal"),
                    self.btn_conv_dir.configure(state="normal"),
                    self.btn_build_toc.configure(state="normal"),
                    self.btn_start_conv.configure(state="normal" if self.pending_audio_files else "disabled"),
                ))

        threading.Thread(target=worker, daemon=True).start()

    # ------------------------------------------------------------------
    # Forensics Tab Actions
    # ------------------------------------------------------------------
    def _fx_append_log(self, level: str, text: str) -> None:
        self.fx_log_lines.append((level, text))
        log_w = getattr(self, "forensics_log", None)
        try:
            if log_w is not None and log_w.winfo_exists():
                log_w.configure(state="normal")
                log_w.insert("end", text + "\n", level)
                log_w.see("end")
                log_w.configure(state="disabled")
        except tk.TclError:
            pass

    def _render_fx_log(self) -> None:
        log_w = getattr(self, "forensics_log", None)
        try:
            if log_w is not None and log_w.winfo_exists():
                log_w.configure(state="normal")
                log_w.delete("1.0", "end")
                for level, text in self.fx_log_lines:
                    log_w.insert("end", text + "\n", level)
                log_w.see("end")
                log_w.configure(state="disabled")
        except tk.TclError:
            pass

    def _set_fx_result_text(self, text: str, tag: str) -> None:
        self.fx_result_var.set(text)
        lbl = getattr(self, "fx_result_lbl", None)
        try:
            if lbl is not None and lbl.winfo_exists():
                color = {"ok": STATUS_OK, "warn": STATUS_WARN, "bad": STATUS_BAD}.get(tag, FG_MAIN)
                lbl.configure(fg=color)
        except tk.TclError:
            pass

    def _set_fx_save_state(self, enabled: bool) -> None:
        btn = getattr(self, "fx_save_btn", None)
        try:
            if btn is not None and btn.winfo_exists():
                btn.configure(state="normal" if enabled else "disabled")
        except tk.TclError:
            pass

    def _get_fx_binary(self) -> Optional[Path]:
        if self.forensics_bin_path and Path(self.forensics_bin_path).is_file():
            return Path(self.forensics_bin_path)
        found = find_sd_forensic_binary()
        if found:
            self.forensics_bin_path = found
            self._update_fx_bin_label()
            return found
        return None

    def _update_fx_bin_label(self) -> None:
        lbl = getattr(self, "fx_bin_lbl", None)
        open_btn = getattr(self, "fx_open_btn", None)
        has_bin = bool(self.forensics_bin_path and Path(self.forensics_bin_path).is_file())
        try:
            if lbl is not None and lbl.winfo_exists():
                if has_bin:
                    p = str(self.forensics_bin_path)
                    if len(p) > 46:
                        p = "…" + p[-45:]
                    lbl.configure(text=self.t("fx_bin_found").format(path=p))
                else:
                    lbl.configure(text=self.t("fx_bin_missing"))
            if open_btn is not None and open_btn.winfo_exists():
                open_btn.configure(state="normal" if has_bin else "disabled")
        except tk.TclError:
            pass

    def _choose_fx_binary(self) -> None:
        if self.forensics_running:
            return
        exe = "sd-forensic.exe" if sys.platform.startswith("win") else "sd-forensic"
        p = filedialog.askopenfilename(
            title=self.t("fx_select_bin_title"),
            filetypes=[("sd-forensic", exe), ("Executáveis", "*"), ("Todos os arquivos", "*.*")],
        )
        if p:
            self.forensics_bin_path = Path(p)
            self._update_fx_bin_label()

    def _open_sd_forensic_gui(self) -> None:
        binary = self._get_fx_binary()
        if not binary:
            messagebox.showwarning(self.t("fx_title"), self.t("fx_binary_missing_body"))
            return
        kw: Dict[str, object] = {}
        if sys.platform.startswith("win"):
            kw["creationflags"] = getattr(subprocess, "CREATE_NEW_PROCESS_GROUP", 0) | getattr(subprocess, "DETACHED_PROCESS", 0)
        try:
            subprocess.Popen(
                [str(binary)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, **kw
            )
        except Exception as e:
            messagebox.showerror(self.t("fx_title"), self.t("fx_open_gui_fail").format(e=e))

    def _choose_fx_target(self) -> None:
        if self.forensics_running:
            return
        d = filedialog.askdirectory(title=self.t("fx_target"))
        if d:
            self.forensics_target_var.set(d)

    def _on_fx_mode_change(self, _evt=None) -> None:
        label = self.forensics_mode_var.get()
        inverse = {v: k for k, v in getattr(self, "_fx_mode_labels", {}).items()}
        self.forensics_mode_code = inverse.get(label, "quick")
        cb = getattr(self, "fx_size_cb", None)
        try:
            if cb is not None and cb.winfo_exists():
                cb.configure(state="readonly" if self.forensics_mode_code == "quick" else "disabled")
        except tk.TclError:
            pass

    def _on_fx_size_change(self, _evt=None) -> None:
        code = getattr(self, "_fx_size_map", {}).get(self.forensics_size_var.get())
        if code:
            self.forensics_size_code = code

    def _start_sd_forensics(self) -> None:
        if self.forensics_running:
            return
        binary = self._get_fx_binary()
        if not binary:
            messagebox.showwarning(self.t("fx_title"), self.t("fx_binary_missing_body"))
            return
        target_s = self.forensics_target_var.get().strip()
        if not target_s or not Path(target_s).is_dir():
            messagebox.showwarning(self.t("fx_title"), self.t("fx_needs_target"))
            return
        mode = self.forensics_mode_code
        mode_label = self.t({"quick": "fx_mode_quick", "full": "fx_mode_full", "map": "fx_mode_map"}.get(mode, "fx_mode_quick"))
        if not messagebox.askyesno(
            self.t("fx_confirm_title"),
            self.t("fx_confirm_body").format(alvo=target_s, modo=mode_label),
        ):
            return

        self.forensics_running = True
        self.forensics_report = None
        self.forensics_stop.clear()
        self.fx_progress_pct = 0.0
        self.fx_log_lines.clear()
        self._render_fx_log()
        self._set_fx_result_text("", "info")
        self.fx_status_var.set(self.t("fx_status_running"))

        def set_widget(widget_name: str, state: str) -> None:
            w = getattr(self, widget_name, None)
            try:
                if w is not None and w.winfo_exists():
                    w.configure(state=state)
            except tk.TclError:
                pass

        set_widget("fx_prog", "normal")
        prog = getattr(self, "fx_prog", None)
        if prog is not None and prog.winfo_exists():
            prog.configure(value=0)
        set_widget("fx_start_btn", "disabled")
        set_widget("fx_bin_btn", "disabled")
        set_widget("fx_open_btn", "disabled")
        set_widget("fx_save_btn", "disabled")
        set_widget("fx_abort_btn", "normal")

        cmd = [str(binary), "--cli", "--json", "--target", target_s, "--mode", mode]
        if mode == "quick":
            cmd += ["--size", self.forensics_size_code or "32"]
        if self.forensics_pre_clean_var.get():
            cmd.append("--pre-clean")
        if self.forensics_delete_after_var.get():
            cmd.append("--delete-after")

        def worker() -> None:
            rc = -1
            proc = None
            try:
                kw: Dict[str, object] = {}
                if sys.platform.startswith("win"):
                    kw["creationflags"] = getattr(subprocess, "CREATE_NO_WINDOW", 0x08000000)
                proc = subprocess.Popen(
                    cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                    text=True, encoding="utf-8", errors="replace", bufsize=1, **kw,
                )
                self.forensics_proc = proc
                if proc.stdout is not None:
                    for raw in proc.stdout:
                        line = raw.strip()
                        if not line:
                            continue
                        try:
                            obj = json.loads(line)
                        except Exception:
                            self.forensics_queue.put(("fx_log", "info", line))
                            continue
                        typ = obj.get("type")
                        if typ == "log":
                            self.forensics_queue.put(("fx_log", str(obj.get("level", "info")), str(obj.get("text", ""))))
                        elif typ == "progress":
                            self.forensics_queue.put(("fx_progress", obj))
                        elif typ == "finished":
                            self.forensics_queue.put(("fx_finished", obj))
                        elif typ == "map_done":
                            self.forensics_queue.put(("fx_map_done", obj))
                        elif typ == "error":
                            self.forensics_queue.put(("fx_log", "error", str(obj.get("text", ""))))
                        else:
                            self.forensics_queue.put(("fx_log", "info", line))
                rc = proc.wait()
            except Exception as e:
                self.forensics_queue.put(("fx_error", str(e)))
            finally:
                self.forensics_proc = None
                self.forensics_queue.put(("fx_done", rc, self.forensics_stop.is_set()))

        threading.Thread(target=worker, daemon=True).start()

    def _abort_sd_forensics(self) -> None:
        if not self.forensics_running:
            return
        self.forensics_stop.set()
        self.fx_status_var.set(self.t("fx_cancelling"))
        self._fx_append_log("warn", self.t("fx_cancelling"))
        proc = self.forensics_proc
        if proc is not None and proc.poll() is None:
            try:
                proc.terminate()
            except Exception:
                pass

            def _force_kill() -> None:
                try:
                    if proc.poll() is None:
                        proc.kill()
                except Exception:
                    pass

            threading.Timer(3.0, _force_kill).start()

    def _save_fx_report(self) -> None:
        if not self.forensics_report:
            messagebox.showinfo(self.t("fx_title"), self.t("fx_no_report"))
            return
        p = filedialog.asksaveasfilename(
            title=self.t("fx_save_report"),
            defaultextension=".json",
            initialfile="relatorio_sd_forense.json",
            filetypes=[("JSON", "*.json"), ("Todos os arquivos", "*.*")],
        )
        if not p:
            return
        try:
            Path(p).write_text(
                json.dumps(self.forensics_report, indent=2, ensure_ascii=False, default=str),
                encoding="utf-8",
            )
            self._fx_append_log("ok", self.t("fx_report_saved").format(path=p))
            messagebox.showinfo(self.t("fx_title"), self.t("fx_report_saved").format(path=p))
        except Exception as e:
            messagebox.showerror(self.t("fx_title"), str(e))

    def _handle_fx_event(self, ev: tuple) -> None:
        kind = ev[0]
        if kind == "fx_log":
            _, level, text = ev
            self._fx_append_log(level, text)
        elif kind == "fx_progress":
            p = ev[1]
            try:
                pct = float(p.get("pct") or 0.0)
            except (TypeError, ValueError):
                pct = 0.0
            self.fx_progress_pct = pct
            prog = getattr(self, "fx_prog", None)
            try:
                if prog is not None and prog.winfo_exists():
                    prog.configure(value=int(max(0.0, min(1.0, pct)) * 1000))
            except tk.TclError:
                pass
            phase = str(p.get("phase", ""))
            gib = 1024.0 ** 3
            done = float(p.get("bytes_done") or 0) / gib
            total = float(p.get("bytes_total") or 0) / gib
            elapsed = float(p.get("elapsed_s") or 0)
            parts = [self.t("fx_status_running"), f"{phase} {pct * 100:.1f}%", f"{done:.2f}/{total:.2f} GiB", f"{elapsed:.0f}s"]
            if p.get("eta_s") is not None:
                try:
                    parts.append(f"ETA {float(p['eta_s']):.0f}s")
                except (TypeError, ValueError):
                    pass
            self.fx_status_var.set(" | ".join(parts))
        elif kind == "fx_finished":
            obj = ev[1]
            rep = obj.get("report")
            self.forensics_report = rep if isinstance(rep, dict) else obj
            verdict = str(obj.get("verdict", ""))
            detail = str(obj.get("detail", ""))
            lines = [verdict, detail]
            metrics = rep.get("metricas") if isinstance(rep, dict) else None
            counters = rep.get("contadores") if isinstance(rep, dict) else None
            if isinstance(metrics, dict):
                try:
                    lines.append(
                        f"Tempo: {float(metrics.get('tempo_s', 0)):.1f}s | "
                        f"Escrita média: {float(metrics.get('escrita_mbps_media', 0)):.1f} MB/s | "
                        f"Leitura média: {float(metrics.get('leitura_mbps_media', 0)):.1f} MB/s | "
                        f"fsync médio: {float(metrics.get('fsync_media_ms', 0)):.2f} ms"
                    )
                except (TypeError, ValueError):
                    pass
            if isinstance(counters, dict):
                lines.append(
                    f"Blocos escritos: {counters.get('blocos_escritos', 0)} | "
                    f"Verificados: {counters.get('blocos_verificados', 0)} | "
                    f"Wrap: {counters.get('erros_wrap', 0)} | "
                    f"Bitflip/corrupção: {counters.get('erros_bitflip', 0)} | "
                    f"I/O: {counters.get('erros_io', 0)}"
                )
            tag = "ok" if "PASS" in verdict else ("warn" if "ABORT" in verdict else "bad")
            self._set_fx_result_text("\n".join(lines), tag)
            if verdict:
                self._fx_append_log(tag, f"{verdict} — {detail}")
            self._set_fx_save_state(True)
        elif kind == "fx_map_done":
            obj = ev[1]
            rep = obj.get("report")
            self.forensics_report = rep if isinstance(rep, dict) else obj
            gib = 1024.0 ** 3
            good = float(obj.get("good_bytes") or 0) / gib
            corrupt = float(obj.get("corrupt_bytes") or 0) / gib
            werr = float(obj.get("write_err_bytes") or 0) / gib
            rerr = float(obj.get("read_err_bytes") or 0) / gib
            untested = float(obj.get("untested_bytes") or 0) / gib
            aborted = bool(obj.get("aborted"))
            has_err = bool(obj.get("corrupt_bytes") or obj.get("write_err_bytes") or obj.get("read_err_bytes"))
            verdict = "ABORTADO" if aborted else ("MAPA OK — todos os blocos bons" if not has_err else "MAPA COM FALHAS")
            lines = [
                verdict,
                f"Bons: {good:.2f} GiB | Corrompidos: {corrupt:.2f} GiB | "
                f"Erro escrita: {werr:.2f} GiB | Erro leitura: {rerr:.2f} GiB | "
                f"Não testados: {untested:.2f} GiB",
            ]
            lg = obj.get("largest_good")
            if isinstance(lg, dict):
                try:
                    off = int(lg.get("offset_bytes") or 0)
                    length = int(lg.get("len_bytes") or 0)
                    lines.append(
                        f"Maior região contínua boa: {length / gib:.2f} GiB em {off / gib:.2f} GiB (0x{off:X})"
                    )
                except (TypeError, ValueError):
                    pass
            tag = "warn" if aborted else ("ok" if not has_err else "bad")
            self._set_fx_result_text("\n".join(lines), tag)
            self._fx_append_log(tag, lines[0] + " — " + lines[1])
            self._set_fx_save_state(True)
        elif kind == "fx_error":
            text = str(ev[1])
            self._fx_append_log("error", text)
            self.fx_status_var.set(self.t("fx_status_error"))
            messagebox.showerror(self.t("fx_title"), text)
        elif kind == "fx_done":
            _, rc, was_cancelled = ev
            self.forensics_running = False
            self.forensics_proc = None

            def set_widget(widget_name: str, state: str) -> None:
                w = getattr(self, widget_name, None)
                try:
                    if w is not None and w.winfo_exists():
                        w.configure(state=state)
                except tk.TclError:
                    pass

            set_widget("fx_start_btn", "normal")
            set_widget("fx_bin_btn", "normal")
            set_widget("fx_abort_btn", "disabled")
            self._update_fx_bin_label()
            self._set_fx_save_state(self.forensics_report is not None)
            if was_cancelled or rc == 130:
                self.fx_status_var.set(self.t("fx_status_cancelled"))
            elif rc == 0:
                self.fx_status_var.set(self.t("fx_status_finished"))
            else:
                self.fx_status_var.set(self.t("fx_status_error"))
                if not self.fx_log_lines:
                    self._fx_append_log("error", self.t("fx_status_error"))

    def _poll_forensics_queues(self) -> None:
        try:
            while True:
                self._handle_fx_event(self.forensics_queue.get_nowait())
        except queue.Empty:
            pass
        try:
            while True:
                self._handle_img_event(self.img_verify_queue.get_nowait())
        except queue.Empty:
            pass
        try:
            self.after(100, self._poll_forensics_queues)
        except tk.TclError:
            pass

    # ------------------------------------------------------------------
    # Image Verifier Add-in Actions
    # ------------------------------------------------------------------
    def _refresh_img_dat_note(self) -> None:
        current = self.img_dat_path_var.get().strip()
        bundled = find_bundled_redump_dat()
        if not current:
            key = "vi_dat_none_note"
        elif bundled is not None and Path(current).resolve() == bundled.resolve():
            key = "vi_dat_bundled_note"
        else:
            key = "vi_dat_external_note"
        self.img_dat_note_var.set(self.t(key))

    def _choose_img_dat(self) -> None:
        if self.img_verify_running:
            return
        p = filedialog.askopenfilename(
            title=self.t("vi_dat_dialog"),
            filetypes=[("Redump DAT (XML/ZIP)", "*.dat *.xml *.zip"), ("Todos os arquivos", "*.*")],
        )
        if p:
            self.img_dat_path_var.set(p)
            self._refresh_img_dat_note()

    def _clear_img_dat(self) -> None:
        if self.img_verify_running:
            return
        bundled = find_bundled_redump_dat()
        self.img_dat_path_var.set(str(bundled) if bundled is not None else "")
        self._refresh_img_dat_note()

    def _start_image_verification(self) -> None:
        if self.img_verify_running:
            return
        sd = self.sd_path
        if sd is None or not Path(sd).is_dir():
            messagebox.showwarning(self.t("vi_error_title"), self.t("warn_sd"))
            return
        dat_s = self.img_dat_path_var.get().strip()
        dat_path = Path(dat_s) if dat_s else find_bundled_redump_dat()
        if dat_path is not None and dat_s == "":
            self.img_dat_path_var.set(str(dat_path))
        self._refresh_img_dat_note()
        if dat_path is not None and not dat_path.is_file():
            messagebox.showerror(self.t("vi_error_title"), f".dat: {dat_path}")
            return

        self.img_verify_running = True
        self.img_verify_cancel.clear()
        self.img_results = []
        self.img_log_lines = []
        self.img_status_var.set(self.t("vi_scanning"))
        tree = getattr(self, "img_tree", None)
        try:
            if tree is not None and tree.winfo_exists():
                for iid in tree.get_children():
                    tree.delete(iid)
        except tk.TclError:
            pass
        prog = getattr(self, "img_prog", None)
        try:
            if prog is not None and prog.winfo_exists():
                prog.configure(value=0)
        except tk.TclError:
            pass
        start_btn = getattr(self, "img_start_btn", None)
        cancel_btn = getattr(self, "img_cancel_btn", None)
        try:
            if start_btn is not None and start_btn.winfo_exists():
                start_btn.configure(state="disabled")
            if cancel_btn is not None and cancel_btn.winfo_exists():
                cancel_btn.configure(state="normal")
        except tk.TclError:
            pass

        def worker() -> None:
            try:
                def progress_cb(done: int, total: int, label: str) -> None:
                    self.img_verify_queue.put(("img_progress", done, total, label))

                def log_cb(msg: str) -> None:
                    self.img_verify_queue.put(("img_log", msg))

                def on_result(res: object) -> None:
                    self.img_verify_queue.put(("img_result", res))

                results, dat = verify_ps1_images(
                    Path(sd),
                    dat_path=dat_path,
                    progress_cb=progress_cb,
                    log=log_cb,
                    cancel_cb=lambda: self.img_verify_cancel.is_set(),
                    on_result=on_result,
                )
                self.img_verify_queue.put(("img_done", "ok", len(results), dat.header_name if dat else ""))
            except ImageVerificationCancelled:
                self.img_verify_queue.put(("img_done", "cancelled", None, ""))
            except Exception as e:
                self.img_verify_queue.put(("img_done", "error", None, str(e)))

        threading.Thread(target=worker, daemon=True).start()

    def _cancel_image_verification(self) -> None:
        if not self.img_verify_running:
            return
        self.img_verify_cancel.set()
        self.img_status_var.set(self.t("vi_cancelling"))
        cancel_btn = getattr(self, "img_cancel_btn", None)
        try:
            if cancel_btn is not None and cancel_btn.winfo_exists():
                cancel_btn.configure(state="disabled")
        except tk.TclError:
            pass

    def _img_status_tag(self, status: str) -> str:
        if status == IMG_STATUS_REDUMP_OK:
            return "ok"
        if status in (IMG_STATUS_CORRUPT, IMG_STATUS_HASH_MISMATCH):
            return "bad"
        return "warn"

    def _img_passes_filter(self, tag: str) -> bool:
        filtro = self.img_filter_var.get()
        tag = (tag or "").lower()
        if filtro == "Todos":
            return True
        if filtro == "Apenas Erros":
            return tag == "bad"
        if filtro == "Erros e Avisos":
            return tag in ("bad", "warn")
        if filtro == "Apenas OK":
            return tag == "ok"
        return True

    def _refresh_img_tree(self) -> None:
        tree = getattr(self, "img_tree", None)
        if tree is None or not tree.winfo_exists():
            return
        tree.delete(*tree.get_children())
        if not self.img_group_by_game_var.get():
            for res in self.img_results:
                self._insert_img_result_ui(res)
            return
        games: dict[str, dict] = {}
        for res in self.img_results:
            rel = str(getattr(res, "rel_path", ""))
            game = rel.rsplit("/", 1)[0] if "/" in rel else rel
            kind = str(getattr(res, "kind", "")).upper()
            status = str(getattr(res, "status", ""))
            g = games.setdefault(game, {"size": 0, "total": 0, "ok": 0, "bad": 0})
            if kind == "CUE":
                if status == IMG_STATUS_CORRUPT:
                    g["bad"] += 1
                continue
            g["size"] += int(getattr(res, "size_bytes", 0))
            g["total"] += 1
            if status == IMG_STATUS_REDUMP_OK:
                g["ok"] += 1
            elif status in (IMG_STATUS_CORRUPT, IMG_STATUS_HASH_MISMATCH):
                g["bad"] += 1
        last_id = None
        for game, g in games.items():
            if g["bad"] > 0:
                st, tag = "Erro", "bad"
            elif g["total"] > 0 and g["ok"] == g["total"]:
                st, tag = IMG_STATUS_REDUMP_OK, "ok"
            else:
                st, tag = "Aviso", "warn"
            if not self._img_passes_filter(tag):
                continue
            last_id = tree.insert("", "end", values=(
                game,
                "JOGO",
                _fmt_size(g["size"]),
                "—",
                "—",
                "—",
                st,
                f"{g['ok']}/{g['total']} faixa(s) OK",
            ), tags=(tag,))
        if last_id:
            tree.see(last_id)

    def _insert_img_result_ui(self, res: object) -> None:
        tree = getattr(self, "img_tree", None)
        try:
            if tree is None or not tree.winfo_exists():
                return
            kind = str(getattr(res, "kind", "")).upper()
            status = str(getattr(res, "status", ""))
            if kind == "CUE" and status != IMG_STATUS_CORRUPT:
                return
            tag = self._img_status_tag(status)
            if not self._img_passes_filter(tag):
                return
            crc = getattr(res, "crc32", "") or "—"
            md5 = getattr(res, "md5", "") or "—"
            sha1 = getattr(res, "sha1", "") or "—"
            item_id = tree.insert("", "end", values=(
                getattr(res, "rel_path", ""),
                kind,
                _fmt_size(int(getattr(res, "size_bytes", 0))),
                crc,
                md5,
                sha1,
                status,
                getattr(res, "details", ""),
            ), tags=(tag,))
            tree.see(item_id)
        except tk.TclError:
            pass

    def _handle_img_event(self, ev: tuple) -> None:
        kind = ev[0]
        if kind == "img_log":
            msg = str(ev[1])
            self.img_log_lines.append(msg)
            self.img_status_var.set(msg)
        elif kind == "img_progress":
            _, done, total, label = ev
            prog = getattr(self, "img_prog", None)
            try:
                if prog is not None and prog.winfo_exists():
                    prog.configure(value=int(max(0, min(1000, (done * 1000 // total) if total else 0))))
            except tk.TclError:
                pass
            self.img_status_var.set(f"{_fmt_size(int(done))} / {_fmt_size(int(total))} — {label}")
        elif kind == "img_result":
            res = ev[1]
            self.img_results.append(res)
            if self.img_group_by_game_var.get():
                self._refresh_img_tree()
            else:
                self._insert_img_result_ui(res)
        elif kind == "img_done":
            _, status, count, extra = ev
            self.img_verify_running = False
            start_btn = getattr(self, "img_start_btn", None)
            cancel_btn = getattr(self, "img_cancel_btn", None)
            try:
                if start_btn is not None and start_btn.winfo_exists():
                    start_btn.configure(state="normal")
                if cancel_btn is not None and cancel_btn.winfo_exists():
                    cancel_btn.configure(state="disabled")
            except tk.TclError:
                pass
            if status == "ok":
                n = int(count or len(self.img_results))
                if n == 0:
                    self.img_status_var.set(self.t("vi_no_images"))
                else:
                    tally: Dict[str, int] = {}
                    for r in self.img_results:
                        st = str(getattr(r, "status", ""))
                        tally[st] = tally.get(st, 0) + 1
                    summary = " | ".join(f"{k}: {v}" for k, v in tally.items())
                    self.img_status_var.set(self.t("vi_done").format(count=n) + " " + summary)
            elif status == "cancelled":
                if self.img_results:
                    self.img_status_var.set(self.t("vi_partial").format(count=len(self.img_results)))
                else:
                    self.img_status_var.set(self.t("vi_cancelled"))
            else:
                self.img_status_var.set(self.t("vi_cancelled"))
                messagebox.showerror(self.t("vi_error_title"), str(extra))


def main() -> None:
    rc = sd_format.handle_elevated_cli(sys.argv)
    if rc is not None:
        sys.exit(rc)
    app = PicoManagerApp()
    app.mainloop()


if __name__ == "__main__":
    main()
