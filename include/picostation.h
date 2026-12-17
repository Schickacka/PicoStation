#include "hardware/pwm.h"
#include "pico/multicore.h"
#include "pseudo_atomics.h"

namespace picostation {

namespace audioControlModes {
enum : unsigned int {
    NORMAL = 0b00,
    LEVELMETER = 0b01,
    PEAKMETER = 0b10,
    ALTNORMAL = 0b11,
};
}

enum class FileListingStates {
    IDLE,
    GOTO_ROOT,
    GOTO_PARENT,
    GOTO_DIRECTORY,
    GET_NEXT_CONTENTS,
    MOUNT_FILE,
    PROCESS_FILES,
    GET_COVER,
    GET_CFG,
    GET_BG,
    GET_CHEAT,
    GET_SYSINFO,
    SAVE_CFG,
    GET_LASTGAME,
    MOUNT_LASTGAME,
    PP_SCAN_SD,
    PP_MOUNT_SD,
    PP_EXIT,
    PP_GET_ART,
    SD_REMOUNT
};

enum class MenuDataKind {
    NONE,
    LISTING,
    CFG,
    COVER,
    CHEAT,
    BG,
    SYSINFO,
    LASTGAME,
    PP_META,
    PP_ART
};

extern pseudoatomic<FileListingStates> g_fileListingState;
extern pseudoatomic<uint32_t> g_fileArg;
extern pseudoatomic<uint32_t> g_fileCmdSeq;
extern pseudoatomic<MenuDataKind> g_readyDataKind;

// Hardware spinlock protecting atomic dual-core transitions of
// {needFileCheckAction, g_fileArg, g_fileCmdSeq, listReadyState, g_readyDataKind}
// between Core 0 (cmd.cpp / reset) and Core 1 (i2s.cpp).
void initFileCmdLock();
uint32_t lockFileCmd();
void unlockFileCmd(uint32_t savedIrq);

struct PWMSettings {
    const unsigned int gpio;
    unsigned int sliceNum;
    pwm_config config;
    uint16_t wrap;
    const unsigned int clkdiv;
    const bool invert;
    uint16_t level;
};

extern pseudoatomic<bool> g_coreReady[2];
extern volatile bool g_ioQuiesce;
extern volatile bool g_ioIdleAck;

extern volatile uint8_t g_saveCfgBuf[512];
extern volatile uint32_t g_saveCfgLen;
extern volatile bool g_savingCfg;
extern uint8_t g_lastCheatMask[16];
extern volatile uint32_t g_lastCheatMaskPos;
extern volatile bool g_settingLastCheats;

extern unsigned int g_soctOffset;
extern unsigned int g_subqOffset;

extern volatile bool g_subqDelay;
extern volatile int g_subqCallbacks;
extern volatile int g_targetPlaybackSpeed;
extern volatile unsigned int g_audioCtrlMode;
extern volatile bool g_audioMuted;
extern volatile bool g_audioAttenuated;

[[noreturn]] void core0Entry();  // Reset, playback speed, Sled, soct, subq
[[noreturn]] void core1Entry();  // I2S, sdcard, modchip

void initHW();
void updatePlaybackSpeed();
void setOverclock(bool enable);
void cancelSubqAlarm();
void requestHardReset();
void reset(uint8_t resetMode = 1);
}  // namespace picostation

