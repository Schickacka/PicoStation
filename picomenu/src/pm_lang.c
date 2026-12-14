#include "pm_lang.h"

// Note: strings use Latin-1 hex escapes so accented characters match pmFontSprites exactly:
//   \xe0=à  \xe1=á  \xe2=â  \xe3=ã  \xe7=ç  \xe9=é  \xea=ê  \xed=í  \xf3=ó  \xf4=ô  \xf5=õ  \xfa=ú
//   \xd6=Ö  \xfc=ü  \x8c=SELECT  \x96=START  \x97=L2  \x98=R2

static const MenuStrings s_langEn = {
    .loading         = "Please Wait Loading...",
    .of              = "of",
    .emptyFolder     = "Empty Folder",
    .noSdCard        = "No SD Card",
    .open            = "Open",
    .back            = "Back",
    .credits         = "Info & Credits",
    .sysInfo         = "System Info",
    .sysInfoTitle    = "SYSTEM INFORMATION",
    .updater         = "Updater",
    .fastBoot        = "Fast Boot",
    .regularBoot     = "Regular Boot",
    .picoPlayerMedia = "PicoPlayer Media",
    .hugeThanks      = "Huge thanks to",
    .enterBootloader = "Enter rp2040 to bootloader",
    .cheats          = "Cheats",
    .overclock       = "Overclock",
    .edcCorrection   = "EDC correction",
    .bootsectorFix   = "Bootsector fix",
    .cheatNotFound   = "Cheat file not found",
    .cheatHelpFmt    = "%c Play %c %s -> ON <- OFF\n\x98/\x97 ON/OFF all",
    .lidOpened       = "Lid opened, close for continue",
    .mountFmt        = "%s\nMount %s.cue\n",
    .updateToc       = "Update TOC\n",
    .checkCd         = "Check CD\n",
    .cddaImage       = "CDDA image\n",
    .loadSystemCnf   = "load SYSTEM.CNF\n",
    .sendId          = "Send ID ",
    .rebootPs1       = "Reboot PS1",
    .loadAndExecute  = "Load and execute",
    .exitToBios      = "Exit to BIOS",
    .vuLeft          = "L",
    .vuRight         = "R"
};

static const MenuStrings s_langDe = {
    .loading         = "Bitte Warten, wird geladen...",
    .of              = "von",
    .emptyFolder     = "Leerer Ordner",
    .noSdCard        = "Keine SD-Karte",
    .open            = "\xd6""ffnen",
    .back            = "Zur\xfc""ck",
    .credits         = "Info & Credits",
    .sysInfo         = "Systeminfo",
    .sysInfoTitle    = "SYSTEMINFORMATIONEN",
    .updater         = "Updater",
    .fastBoot        = "Schnellstart",
    .regularBoot     = "Normaler Start",
    .picoPlayerMedia = "PicoPlayer Medien",
    .hugeThanks      = "Vielen Dank an",
    .enterBootloader = "Starte RP2040 Bootloader",
    .cheats          = "Cheats",
    .overclock       = "Overclock",
    .edcCorrection   = "EDC correction",
    .bootsectorFix   = "Bootsector fix",
    .cheatNotFound   = "Cheat file not found",
    .cheatHelpFmt    = "%c Play %c %s -> ON <- OFF\n\x98/\x97 ON/OFF all",
    .lidOpened       = "Lid opened, close for continue",
    .mountFmt        = "%s\nMount %s.cue\n",
    .updateToc       = "Update TOC\n",
    .checkCd         = "Check CD\n",
    .cddaImage       = "CDDA image\n",
    .loadSystemCnf   = "load SYSTEM.CNF\n",
    .sendId          = "Send ID ",
    .rebootPs1       = "Reboot PS1",
    .loadAndExecute  = "Load and execute",
    .exitToBios      = "Exit to BIOS",
    .vuLeft          = "L",
    .vuRight         = "R"
};

static const MenuStrings s_langEs = {
    .loading         = "Por favor espere Cargando...",
    .of              = "de",
    .emptyFolder     = "Carpeta Vac\xed""a",
    .noSdCard        = "Sin Tarjeta SD",
    .open            = "Abrir",
    .back            = "Atr\xe1""s",
    .credits         = "Info y Cr\xe9""ditos",
    .sysInfo         = "Info Sistema",
    .sysInfoTitle    = "INFORMACI\xd3""N DEL SISTEMA",
    .updater         = "Actualizador",
    .fastBoot        = "Arranque R\xe1""pido",
    .regularBoot     = "Arranque Normal",
    .picoPlayerMedia = "PicoPlayer Multimedia",
    .hugeThanks      = "Muchas gracias",
    .enterBootloader = "Entrar a bootloader rp2040",
    .cheats          = "Trucos",
    .overclock       = "Overclock",
    .edcCorrection   = "Correcci\xf3""n EDC",
    .bootsectorFix   = "Correcci\xf3""n Bootsector",
    .cheatNotFound   = "Archivo de trucos no encontrado",
    .cheatHelpFmt    = "%c Jugar %c %s -> ON <- OFF\n\x98/\x97 ON/OFF todo",
    .lidOpened       = "Tapa abierta, cierre para continuar",
    .mountFmt        = "%s\nMontando %s.cue\n",
    .updateToc       = "Actualizando TOC\n",
    .checkCd         = "Verificando CD\n",
    .cddaImage       = "Imagen CDDA\n",
    .loadSystemCnf   = "Leyendo SYSTEM.CNF\n",
    .sendId          = "Enviando ID ",
    .rebootPs1       = "Reiniciando PS1",
    .loadAndExecute  = "Cargando y ejecutando",
    .exitToBios      = "Saliendo a la BIOS",
    .vuLeft          = "I",
    .vuRight         = "D"
};

static const MenuStrings s_langFr = {
    .loading         = "Chargement...",
    .of              = "sur",
    .emptyFolder     = "Dossier vide",
    .noSdCard        = "Aucune carte SD",
    .open            = "Ouvrir",
    .back            = "Retour",
    .credits         = "Infos et Cr\xe9""dits",
    .sysInfo         = "Infos Syst\xe8""me",
    .sysInfoTitle    = "INFORMATIONS SYST\xc8""ME",
    .updater         = "Mise \xe0"" jour",
    .fastBoot        = "Demarrage rapide",
    .regularBoot     = "Demarrage normal",
    .picoPlayerMedia = "PicoPlayer M\xe9""dia",
    .hugeThanks      = "Merci a",
    .enterBootloader = "Entrer en bootloader",
    .cheats          = "Cheats",
    .overclock       = "Overclock",
    .edcCorrection   = "Correction EDC",
    .bootsectorFix   = "Correction Bootsector",
    .cheatNotFound   = "Fichier cheat introuvable",
    .cheatHelpFmt    = "%c Jouer %c %s -> ON <- OFF\n\x98/\x97 ON/OFF tout",
    .lidOpened       = "Couvercle ouvert, fermez pour continuer",
    .mountFmt        = "%s\nMount %s.cue\n",
    .updateToc       = "Update TOC\n",
    .checkCd         = "Check CD\n",
    .cddaImage       = "CDDA image\n",
    .loadSystemCnf   = "load SYSTEM.CNF\n",
    .sendId          = "Send ID ",
    .rebootPs1       = "Reboot PS1",
    .loadAndExecute  = "Load and execute",
    .exitToBios      = "Exit to BIOS",
    .vuLeft          = "G",
    .vuRight         = "D"
};

static const MenuStrings s_langIt = {
    .loading         = "Caricamento in corso...",
    .of              = "di",
    .emptyFolder     = "Cartella Vuota",
    .noSdCard        = "Nessuna scheda SD",
    .open            = "Apri",
    .back            = "Indietro",
    .credits         = "Info e Crediti",
    .sysInfo         = "Info Sistema",
    .sysInfoTitle    = "INFORMAZIONI DI SISTEMA",
    .updater         = "Aggiorna",
    .fastBoot        = "Avvio Veloce",
    .regularBoot     = "Avvio Normale",
    .picoPlayerMedia = "PicoPlayer Media",
    .hugeThanks      = "Un enorme grazie a",
    .enterBootloader = "Entra in bootloader rp2040",
    .cheats          = "Trucchi",
    .overclock       = "Overclock",
    .edcCorrection   = "Correzione EDC",
    .bootsectorFix   = "Correzione Bootsector",
    .cheatNotFound   = "File trucchi non trovato",
    .cheatHelpFmt    = "%c Gioca %c %s -> ON <- OFF\n\x98/\x97 ON/OFF tutto",
    .lidOpened       = "Coperchio aperto, chiudi per continuare",
    .mountFmt        = "%s\nMount %s.cue\n",
    .updateToc       = "Update TOC\n",
    .checkCd         = "Check CD\n",
    .cddaImage       = "CDDA image\n",
    .loadSystemCnf   = "load SYSTEM.CNF\n",
    .sendId          = "Send ID ",
    .rebootPs1       = "Reboot PS1",
    .loadAndExecute  = "Load and execute",
    .exitToBios      = "Exit to BIOS",
    .vuLeft          = "S",
    .vuRight         = "D"
};

// 100% translated PT-BR (lang=8 in official PM config.ini) — translates every string PM left in English!
static const MenuStrings s_langPtBr = {
    .loading         = "Aguarde, carregando...",
    .of              = "de",
    .emptyFolder     = "Pasta vazia",
    .noSdCard        = "Nenhum Cart\xe3""o SD",
    .open            = "Abrir",
    .back            = "Voltar",
    .credits         = "Informa\xe7\xf5""es e Cr\xe9""ditos",
    .sysInfo         = "Informa\xe7\xf5""es",
    .sysInfoTitle    = "INFORMA\xc7\xd5""ES DO SISTEMA",
    .updater         = "Atualizador",
    .fastBoot        = "Inicializa\xe7\xe3""o r\xe1""pida",
    .regularBoot     = "Inicializa\xe7\xe3""o normal",
    .picoPlayerMedia = "Abrir no PicoPlayer",
    .hugeThanks      = "Agradecimentos",
    .enterBootloader = "Entrar no bootloader do rp2040",
    .cheats          = "C\xf3""digos de trapa\xe7""a",
    .overclock       = "Overclock",
    .edcCorrection   = "Corre\xe7\xe3""o EDC",
    .bootsectorFix   = "Corre\xe7\xe3""o Bootsector",
    .cheatNotFound   = "Sem arquivo de trapa\xe7""a",
    .cheatHelpFmt    = "%c Jogar %c %s -> Ligar <- Desl.\n\x98/\x97 Ligar/Desl. tudo",
    .lidOpened       = "Tampa aberta, feche para continuar",
    .mountFmt        = "%s\nMontando %s.cue\n",
    .updateToc       = "Atualizando TOC\n",
    .checkCd         = "Verificando CD\n",
    .cddaImage       = "Imagem CDDA\n",
    .loadSystemCnf   = "Lendo SYSTEM.CNF\n",
    .sendId          = "Enviando ID ",
    .rebootPs1       = "Reiniciando PS1",
    .loadAndExecute  = "Carregando e executando",
    .exitToBios      = "Saindo para a BIOS",
    .vuLeft          = "E",
    .vuRight         = "D"
};

static int s_langId = 8;
const MenuStrings *g_lang = &s_langPtBr; // Default PT-BR (overridden by config.ini lang=0..10 if set)

void pmLangSelect(int langId) {
    s_langId = langId;
    switch (langId) {
        case 0:  g_lang = &s_langEn;   break;
        case 1:  g_lang = &s_langDe;   break;
        case 2:  g_lang = &s_langEs;   break;
        case 3:  g_lang = &s_langFr;   break;
        case 5:  g_lang = &s_langIt;   break;
        case 8:  g_lang = &s_langPtBr; break; // Official PM Portuguese (BR) ID!
        default: g_lang = &s_langPtBr; s_langId = 8; break;
    }
}

int pmLangCurrent(void) { return s_langId; }
