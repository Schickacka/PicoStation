#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "ps1/cdrom.h"
#include "psxproject/cdrom.h"
#include "psxproject/delay.h"

// Exact PM PicoStation custom Mechacon command IDs (sent via CDROM_CMD_TEST 0x19, subcmd 0x50)
typedef enum {
    PICO_CMD_NONE              = 0x0,
    PICO_CMD_GOTO_ROOT         = 0x1,
    PICO_CMD_GOTO_PARENT       = 0x2,
    PICO_CMD_GOTO_DIRECTORY    = 0x3,
    PICO_CMD_GET_NEXT_CONTENTS = 0x4,
    PICO_CMD_MOUNT_FILE        = 0x5,
    PICO_CMD_IO_COMMAND        = 0x6,
    PICO_CMD_IO_DATA           = 0x7,
    PICO_CMD_EXTENDED          = 0x8,
    PICO_CMD_GET_COVER         = 0x9,
    PICO_CMD_BOOTLOADER        = 0xA,
    PICO_CMD_GET_CHEAT         = 0xB,
    PICO_CMD_PICOPLAYER        = 0xC
} PicoCommand;

typedef enum {
    PICO_PP_SCAN_SD           = 0,
    PICO_PP_MOUNT_SD          = 1,
    PICO_PP_EXIT              = 2,
    PICO_PP_GET_ART_MASK      = 0x0100,
    PICO_PP_SELECT_TRACK_MASK = 0x0200
} PicoPlayerSubCmd;

// Extended subcommand arguments: arg = (ext << 1) | value
typedef enum {
    PICO_EXT_SKIP_BOOTSECTOR = 1, // arg 2 (off) / 3 (on -> skip bootsector)
    PICO_EXT_SKIP_EDC        = 2, // arg 4 (off) / 5 (on -> skip EDC)
    PICO_EXT_GET_CFG         = 3, // arg 6
    PICO_EXT_GET_BG          = 4, // arg 8
    PICO_EXT_OVERCLOCK       = 5, // arg 10 (off) / 11 (on)
    PICO_EXT_HARD_RESET      = 6, // arg 13 -> RP2040 pulses PS1 Pin::RESET for clean Full Boot
    PICO_EXT_GET_SYSINFO     = 7, // arg 14 -> RP2040 fills SYS1 telemetry at PICO_LBA_SYSINFO
    PICO_EXT_SAVE_CFG        = 8, // arg 16/17 -> PicoMenu persist config hook
    PICO_EXT_GET_LASTGAME    = 9, // arg 18 -> RP2040 fills LASTGAME at PICO_LBA_LASTGAME
    PICO_EXT_MOUNT_LASTGAME  = 10,// arg 20 -> RP2040 mounts SD:/lastgame.txt
    PICO_EXT_SET_LASTCHEATS  = 11,// arg 22/23 -> begin/end 16-byte lastgame cheat bitmask stream
    PICO_EXT_SD_REMOUNT      = 12 // arg (12<<1)=unmount / (12<<1)|1=remount SD
} PicoExtendedCmd;

// Exact PM virtual LBAs (drive sector = 4650 + LBA)
#define PICO_LBA_LISTING      100 // sector 4750 ("LST1")
#define PICO_LBA_CFG          150 // sector 4800 ("CFG1" / "DEAD")
#define PICO_LBA_SYSINFO      160 // sector 4810 ("SYS1" RP2040 telemetry)
#define PICO_LBA_LASTGAME     165 // sector 4815 ("LSTG" / "DEAD" last played game)
#define PICO_LBA_COVER_BASE   200 // sectors 4850..4857 (8 x 2114 B, "PART" / "DEAD")
#define PICO_LBA_CHEAT_BASE   250 // sectors 4900..4902 (3 x 2048 B, "CHT1" / "CHT0")
#define PICO_LBA_BG_BASE      300 // sectors 4950..4983 (34 x 2316 B, "PART" / "DEAD")
#define PICO_LBA_PP_META_BASE 350 // sectors 5000..5009 ("PPA1" SD:/PicoPlayer/ metadata)
#define PICO_LBA_PP_ART_BASE  360 // sectors 5010..5017 ("PART"/"DEAD" 128x128 8bpp .cov)

static inline void picoSendCommand(uint8_t command, uint16_t argument) {
    for (int w = 0; w < 5000 && cdromBusy; w++) {
        delayMicroseconds(100);
    }
    cdromBusy = false;
    uint8_t test[4] = {
        0x50, // CDROM_TEST_DSP_CMD (0x50 = pass 3 bytes directly to CXD/PicoStation DSP)
        (uint8_t)(0xF0u | (command & 0x0Fu)),
        (uint8_t)((argument >> 8) & 0xFFu),
        (uint8_t)(argument & 0xFFu)
    };
    /* Retry up to 3 times if HC05 returns INT5 (transient busy right after PAUSE)
     * so rapid-scroll GET_COVER or GOTO_DIRECTORY commands are NEVER silently lost! */
    for (int attempt = 0; attempt < 3; attempt++) {
        issueCDROMCommand(CDROM_CMD_TEST, test, sizeof(test));
        waitForINT3();
        if (waitingForInt5) break;
        delayMicroseconds(5000);
    }
}
