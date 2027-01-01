#pragma once

#include <stdint.h>

// All UI strings (encoded in Windows-1252 / Latin-1 to match pmFontSprites 0x21..0xFF)
typedef struct {
    const char *loading;
    const char *of;
    const char *emptyFolder;
    const char *noSdCard;
    const char *open;
    const char *back;
    const char *credits;
    const char *sysInfo;
    const char *sysInfoTitle;
    const char *updater;
    const char *fastBoot;
    const char *regularBoot;
    const char *picoPlayerMedia;
    const char *hugeThanks;
    const char *enterBootloader;
    const char *cheats;
    const char *overclock;
    const char *edcCorrection;
    const char *bootsectorFix;
    const char *cheatNotFound;
    const char *cheatHelpFmt;    // "%c Play   %c %s\n\x88 \x89 Toggle  \x97 \x98 All"
    const char *lidOpened;
    const char *lidSwapHint;
    const char *lidReloading;
    const char *mountFmt;        // "%s\nMount %s.cue\n"
    const char *updateToc;
    const char *checkCd;
    const char *cddaImage;
    const char *loadSystemCnf;
    const char *sendId;
    const char *rebootPs1;
    const char *loadAndExecute;
    const char *exitToBios;
    const char *vuLeft;   /* r\xf3""tulos do VU do PicoPlayer (E/D em PT-BR) */
    const char *vuRight;
    const char *tools;
    const char *settings;
    const char *mcManager;
    const char *padTester;
    const char *sysUpdater;
    const char *comingSoon;
    const char *mcPicoDefault;
    const char *mcMark;
    const char *videoTest;
    const char *spuTest;
    const char *cdBench;
    const char *biosDumper;
    const char *seasonalEvents;
    const char *seasonOff;
    const char *seasonChristmas;
    const char *seasonNewYear;
    const char *modalConfirmFmt; // "%c Confirm   %c Back"
    const char *readingDisc;
    const char *videosCountFmt;  // "%d/%d  (%d videos)"
    const char *autostartInFmt;  // "Autostart in %u s...%s"
    const char *anyBtnCancel;
} MenuStrings;

#define PM_LANG_COUNT 7
#define PM_LANG_NL 11

extern const MenuStrings *g_lang;

void pmLangSelect(int langId);
int pmLangCurrent(void);
int pmLangIndex6(void); // 0:PT-BR 1:EN 2:DE 3:ES 4:FR 5:IT 6:NL
