#pragma once

#include <stddef.h>
#include <stdint.h>

namespace picostation {
class DirectoryListing {
  public:
    
	static void init();
	static void unmount();
	static bool remount(bool checkQuiesce = true);
	static bool isSdPresent();
	static void markSdReadError(bool err);
	static bool needsRemount();
	static void gotoRoot();
    static bool gotoDirectory(const uint32_t index);
    static bool getPath(const uint32_t index, char* filePath);
	static void gotoParentDirectory();
    static bool getDirectoryEntries(const uint32_t offset);
	static uint16_t getDirectoryEntriesCount();
	static uint16_t* getFileListingData();
    static void openCover(const uint32_t index);
    static uint16_t *readCover(const uint32_t part);
    static void openCheat(const uint32_t index);
    static uint16_t *readCheat(const uint32_t part);
    static void openBg(void);
    static uint16_t *readBg(const uint32_t part);
    static void openCfg(void);
    static uint16_t *readCfg(void);
    static void saveCfg(void);
    static void openSysInfo(void);
    static uint16_t *readSysInfo(void);
    static void saveLastGame(const char *cuePath, uint8_t bootMode = 0u, const uint8_t *cheatMask16 = nullptr);
    static void clearLastGame(void);
    static bool loadLastGamePath(char *outPath, size_t cap, uint8_t *outMode = nullptr, uint8_t *outCheatMask16 = nullptr);
    static void openLastGame(void);
    static uint16_t *readLastGame(void);
  private:
	static void combinePaths(const char* filePath1, const char* filePath2, char* newPath);
	static bool getDirectoryEntry(const uint32_t index, char* filePath);
};
}  // namespace picostation

