#define _GNU_SOURCE
#include "directory_listing.h"
#include "pm_cfg_crc.h"

#include <stddef.h>
#include <stdint.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "global.h"
#include "ff.h"
#include "diskio.h"
#include "hardware/adc.h"
#include "hardware/clocks.h"
#include "listingBuilder.h"
#include "logging.h"
#include "picostation.h"

#if DEBUG_FILEIO
#define DEBUG_PRINT(...) printf(__VA_ARGS__)
#else
#define DEBUG_PRINT(...) while (0)
#endif

namespace picostation
{

namespace
{
    char currentDirectory[c_maxFilePathLength + 1];
    listingBuilder* fileListing;
}  // namespace

static FIL cover_fp;
static FIL cheat_fp;
static FIL cfg_fp;
static FIL bg_fp;
static FATFS s_fatFS;
static bool sd_present = false;
static bool s_dirCountValid = false;
static uint16_t s_cachedDirCount = 0;
static uint16_t s_transferBuf[1162];
static bool     s_adcTempInit = false;
static bool     s_sdUsageCached = false;
static uint32_t s_cachedSdTotalMB = 0;
static uint32_t s_cachedSdUsedMB  = 0xFFFFFFFFu;

static bool __time_critical_func(matchesListingFilter)(const FILINFO &entry)
{
    if (entry.fattrib & AM_HID)
    {
        return false;
    }
    if (entry.fattrib & AM_DIR)
    {
        // Hide internal system/player folders from the root PicoMenu listing
        if (currentDirectory[0] == '\0' &&
            (strcasecmp(entry.fname, "UPDATE") == 0 ||
             strcasecmp(entry.fname, "PICOPLAYER") == 0))
        {
            return false;
        }
        return true;
    }
    const size_t len = strlen(entry.fname);
    return len >= 4u && strcasecmp(entry.fname + len - 4u, ".cue") == 0;
}

void __time_critical_func(DirectoryListing::init)()
{
    sd_present = false;
    s_sdUsageCached   = false;
    s_cachedSdTotalMB = 0;
    s_cachedSdUsedMB  = 0xFFFFFFFFu;
    
    memset(&cover_fp, 0, sizeof(FIL));
    memset(&cheat_fp, 0, sizeof(FIL));
    memset(&cfg_fp, 0, sizeof(FIL));
    memset(&bg_fp, 0, sizeof(FIL));
    
    FRESULT fr = f_mount(&s_fatFS, "", 1);
	
	if (FR_OK == fr)
	{
		sd_present = true;
		//panic("f_mount error: (%d)\n", fr);
	}
    
    fileListing = new listingBuilder();
    gotoRoot();
}

void __time_critical_func(DirectoryListing::gotoRoot)()
{ 
    currentDirectory[0] = '\0';
    s_dirCountValid = false;
}

bool __time_critical_func(DirectoryListing::gotoDirectory)(const uint32_t index)
{ 
    char newFolder[c_maxFilePathLength + 1];
    bool result = getDirectoryEntry(index, newFolder); 
    
    if (result)
    {
        combinePaths(currentDirectory, newFolder, currentDirectory);
        s_dirCountValid = false;
    }
    
    DEBUG_PRINT("gotoDirectory: %s\n", currentDirectory);
    return result;
}

bool __time_critical_func(DirectoryListing::getPath)(const uint32_t index, char* filePath)
{ 
    char newFolder[c_maxFilePathLength + 1];
    bool result = getDirectoryEntry(index, newFolder); 
    
    if (result)
    {
        combinePaths(currentDirectory, newFolder, filePath);
    }
    
    return result;
}

void __time_critical_func(DirectoryListing::gotoParentDirectory)()
{
    s_dirCountValid = false;
    uint32_t length = strnlen(currentDirectory, c_maxFilePathLength);
    if (length == 0)
    {
        return;
    }

    uint32_t position = length - 1;

    while (position > 0)
    {
        if (currentDirectory[position] == '/')
        {
            currentDirectory[position] = '\0';
            return;
        }
        
        currentDirectory[position] = '\0';
        position--;
    }

    currentDirectory[0] = '\0';
}

bool __time_critical_func(DirectoryListing::getDirectoryEntries)(const uint32_t offset)
{
    DIR dir;
    FILINFO currentEntry;
    FILINFO nextEntry;
    
    if (!sd_present)
	{
		fileListing->clear();
		fileListing->addString("LST1", 1);
		fileListing->addString("No SD Card", 1);
		fileListing->addTerminator(0, 1);
		return true;
	}
    
    FRESULT res = f_opendir(&dir, currentDirectory);
    
    if (res != FR_OK)
    {
        DEBUG_PRINT("f_opendir error: (%d)\n", res);
        return false;
    }

    fileListing->clear();
    fileListing->addString("LST1", 1);

    uint16_t fileEntryCount = 0;
    uint16_t filesProcessed = 0;
    bool hasNext = false;
	currentEntry.fname[0] = '\0';
	
    res = f_readdir(&dir, &currentEntry);
    if (res == FR_OK && currentEntry.fname[0] != '\0')
    {
        res = f_readdir(&dir, &nextEntry);
        hasNext = (res == FR_OK && nextEntry.fname[0] != '\0');
        
        while (true)
        {
            if (g_ioQuiesce)
            {
                f_closedir(&dir);
                return false;
            }
            if (matchesListingFilter(currentEntry))
            {
                if (filesProcessed >= offset)
                {
                    if (fileListing->addString(currentEntry.fname, currentEntry.fattrib & AM_DIR ? 1 : 0) == false)
                    {
                        break;
                    }
                    fileEntryCount++;
                }
                
                filesProcessed++;
                
                if (filesProcessed >= 4096)
                {
                    hasNext = 0;
                }
            }
            
            if (hasNext == 0)
            {
                break;
            }
            
            currentEntry = nextEntry;
            res = f_readdir(&dir, &nextEntry);
            hasNext = (res == FR_OK && nextEntry.fname[0] != '\0');
        }
    }
    
    if (offset == 0)
    {
		uint16_t totalCount = getDirectoryEntriesCount();
		if (totalCount)
		{
			fileListing->addTerminator(hasNext ? 1 : 0, totalCount);
		}
		else
		{
			fileListing->addTerminator(0, 0xFEFE);
		}
        DEBUG_PRINT("file count: %d\n", totalCount);
    }
    else if (fileEntryCount)
    {
		fileListing->addTerminator(hasNext ? 1 : 0, fileEntryCount);
		DEBUG_PRINT("Entry count: %d\n", fileEntryCount);
    }
    else
	{
		DEBUG_PRINT("Empty directory\n");
		fileListing->addTerminator(0, 0xFEFE);
	}
    
    f_closedir(&dir);
    return true;
}

uint16_t __time_critical_func(DirectoryListing::getDirectoryEntriesCount)()
{
    if (s_dirCountValid)
    {
        return s_cachedDirCount;
    }

    DIR dir;
    FILINFO currentEntry;
    FILINFO nextEntry;
    
	if (!sd_present)
	{
		return 0;
	}
    
    FRESULT res = f_opendir(&dir, currentDirectory);
    
    if (res != FR_OK)
    {
        DEBUG_PRINT("f_opendir error: (%d)\n", res);
        return 0;
    }

    uint16_t fileEntryCount = 0;
    bool hasNext = false;

    res = f_readdir(&dir, &currentEntry);
    
    if (res == FR_OK && currentEntry.fname[0] != '\0')
    {
        res = f_readdir(&dir, &nextEntry);
        hasNext = (res == FR_OK && nextEntry.fname[0] != '\0');
        
        while (true)
        {
            if (g_ioQuiesce)
            {
                f_closedir(&dir);
                return 0;
            }
            if (matchesListingFilter(currentEntry))
            {
				fileEntryCount++;
				
				if (fileEntryCount >= 4096)
				{
					hasNext = 0;
				}
            }
            
            if (hasNext == 0)
            {
                break;
            }
            
            currentEntry = nextEntry;
            res = f_readdir(&dir, &nextEntry);
            hasNext = (res == FR_OK && nextEntry.fname[0] != '\0');
        }
    }
    
    f_closedir(&dir);
    s_cachedDirCount = fileEntryCount;
    s_dirCountValid = true;
    return fileEntryCount;
}

uint16_t* __time_critical_func(DirectoryListing::getFileListingData)()
{
    return fileListing->getData();
}

// Private

void __time_critical_func(DirectoryListing::combinePaths)(const char* filePath1, const char* filePath2, char* newPath)
{ 
    if (!filePath1 || !filePath2 || !newPath)
    {
        return;
    }

    // Build the result directly into newPath (which may alias filePath1) and
    // always keep it NUL-terminated. The previous strncpy/strncat chain could
    // run past the end of a 256-byte buffer for long paths.
    constexpr size_t c_maxLen = c_maxFilePathLength;

    size_t length = strnlen(filePath1, c_maxLen);
    if (length >= c_maxLen)
    {
        length = c_maxLen - 1;
    }

    memmove(newPath, filePath1, length);
    newPath[length] = '\0';

    if (length > 0 && (length + 1) < c_maxLen)
    {
        newPath[length++] = '/';
    }

    const size_t remaining = c_maxLen - length;
    const size_t secondLength = strnlen(filePath2, remaining);

    memcpy(newPath + length, filePath2, secondLength);
    newPath[length + secondLength] = '\0';
}

bool __time_critical_func(DirectoryListing::getDirectoryEntry)(const uint32_t index, char* filePath)
{
    if (index >= 4096)
    {
        return false;
    }

    DIR dir;
    FILINFO currentEntry;
    FILINFO nextEntry;
    FRESULT res = f_opendir(&dir, currentDirectory);
    
    if (res != FR_OK)
    {
        DEBUG_PRINT("f_opendir error: (%d)\n", res);
        return false;
    }

    uint32_t filesProcessed = 0;

    res = f_readdir(&dir, &currentEntry);
    
    if (res == FR_OK && currentEntry.fname[0] != '\0')
    {
        res = f_readdir(&dir, &nextEntry);
        bool hasNext = (res == FR_OK && nextEntry.fname[0] != '\0');
        
        while (true)
        {
            if (matchesListingFilter(currentEntry))
            {
                if (filesProcessed == index)
                {
                    const size_t nameLength = strnlen(currentEntry.fname, c_maxFilePathLength);
                    memcpy(filePath, currentEntry.fname, nameLength);
                    filePath[nameLength] = '\0';
                    f_closedir(&dir);
                    return true;
                }
                
                filesProcessed++;
            }
            
            if (!hasNext)
            {
                break;
            }
            
            currentEntry = nextEntry;
            res = f_readdir(&dir, &nextEntry);
            hasNext = (res == FR_OK && nextEntry.fname[0] != '\0');
        }
    }

    f_closedir(&dir);
    return false;
}

void __time_critical_func(DirectoryListing::openCover)(const uint32_t index)
{
    char filePath[c_maxFilePathLength + 1];
    
    if (cover_fp.obj.fs)
	{
		f_close(&cover_fp);
	}
	
    if (!sd_present)
    {
		return;
	}
	
    if (!getPath(index, filePath))
    {
        return;
    }

    size_t len = strnlen(filePath, c_maxFilePathLength);

    if (len >= 4 && strcasecmp(filePath + len - 4, ".cue") == 0) // is cue file
	{
        len -= 4;
	}
	
    if (len + 4 > c_maxFilePathLength)
    {
        return;
    }

    memcpy(filePath + len, ".cov", 5);
    
	DEBUG_PRINT("openCover: %s\n", filePath);

	f_open(&cover_fp, filePath, FA_READ);
}

uint16_t* __time_critical_func(DirectoryListing::readCover)(const uint32_t part)
{
	UINT readed = 0;
	
	memset(s_transferBuf, 0, sizeof(s_transferBuf));

	if (!cover_fp.obj.fs)
	{
		DEBUG_PRINT("readCover: not found\n");
		s_transferBuf[0] = 'D' | ('E' << 8);
		s_transferBuf[1] = 'A' | ('D' << 8);
		return s_transferBuf;
	}
	
	f_lseek(&cover_fp, part * 2114);
	
	f_read(&cover_fp, &s_transferBuf[3], 2114, &readed);
	s_transferBuf[0] = 'P' | ('A' << 8);
	s_transferBuf[1] = 'R' | ('T' << 8);
	s_transferBuf[2] = static_cast<uint16_t>(part);
	
	DEBUG_PRINT("readCover: part %lu\n", static_cast<unsigned long>(part));
	
	return s_transferBuf;
}

void __time_critical_func(DirectoryListing::openCheat)(const uint32_t index)
{
    char filePath[c_maxFilePathLength + 1];

    if (cheat_fp.obj.fs)
    {
        f_close(&cheat_fp);
    }

    if (!sd_present)
    {
        return;
    }

    if (!getPath(index, filePath))
    {
        return;
    }

    const size_t len = strnlen(filePath, c_maxFilePathLength);
    if (len < 4 || filePath[len - 4] != '.')
    {
        return;
    }

    memcpy(filePath + len - 4, ".cht", 5);
    DEBUG_PRINT("openCheat: %s\n", filePath);
    f_open(&cheat_fp, filePath, FA_READ);
}

uint16_t* __time_critical_func(DirectoryListing::readCheat)(const uint32_t part)
{
    UINT readed = 0;

    memset(s_transferBuf, 0, sizeof(s_transferBuf));

    if (!cheat_fp.obj.fs)
    {
        s_transferBuf[0] = 'C' | ('H' << 8);
        s_transferBuf[1] = 'T' | ('0' << 8);
        return s_transferBuf;
    }

    f_lseek(&cheat_fp, static_cast<FSIZE_t>(part) * 2048u);
    f_read(&cheat_fp, &s_transferBuf[3], 2048, &readed);
    s_transferBuf[0] = 'C' | ('H' << 8);
    s_transferBuf[1] = 'T' | ('1' << 8);
    s_transferBuf[2] = static_cast<uint16_t>(readed);
    return s_transferBuf;
}

void __time_critical_func(DirectoryListing::openBg)(void)
{
    if (bg_fp.obj.fs)
    {
        f_close(&bg_fp);
    }

    if (!sd_present)
    {
        return;
    }

    DEBUG_PRINT("openBg\n");
    f_open(&bg_fp, "background.raw", FA_READ);
}

uint16_t* __time_critical_func(DirectoryListing::readBg)(const uint32_t part)
{
    UINT readed = 0;

    memset(s_transferBuf, 0, sizeof(s_transferBuf));

    if (!bg_fp.obj.fs)
    {
        s_transferBuf[0] = 'D' | ('E' << 8);
        s_transferBuf[1] = 'A' | ('D' << 8);
        return s_transferBuf;
    }

    f_lseek(&bg_fp, static_cast<FSIZE_t>(part) * 2316u);
    f_read(&bg_fp, &s_transferBuf[4], 2316, &readed);
    s_transferBuf[0] = 'P' | ('A' << 8);
    s_transferBuf[1] = 'R' | ('T' << 8);
    s_transferBuf[2] = static_cast<uint16_t>(part);
    s_transferBuf[3] = static_cast<uint16_t>(readed);
    return s_transferBuf;
}

void __time_critical_func(DirectoryListing::openCfg)(void)
{
    if (cfg_fp.obj.fs)
	{
		f_close(&cfg_fp);
	}
	
    if (!sd_present)
    {
		return;
	}
	
	DEBUG_PRINT("openCfg\n");

	f_open(&cfg_fp, "config.ini", FA_READ);
}


// ---- EXTENDED_SAVE_CFG: atomic SD config.ini write on Core 1 ----

void DirectoryListing::saveCfg(void)
{
    // snapshot + clear streaming state on EVERY path (success + error)
    uint32_t len = picostation::g_saveCfgLen;
    picostation::g_savingCfg = false;
    picostation::g_saveCfgLen = 0;
    __dmb();

    if (!sd_present) { return; }
    if (len == 0u || len > 512u || len > sizeof(picostation::g_saveCfgBuf)) { return; }

    static uint8_t buf[sizeof(picostation::g_saveCfgBuf) + 1];
    for (uint32_t i = 0; i < len; i++) buf[i] = picostation::g_saveCfgBuf[i];
    buf[len] = 0;

    // size + CRC32 validate BEFORE touching SD; no partial data ever reaches config.ini
    if (!pmValidateCfgCrc(buf, len)) { return; }

    const char *tmp = "config.tmp";
    const char *dst = "config.ini";

    // close any read handle on config.ini BEFORE unlink/rename
    if (cfg_fp.obj.fs) { f_close(&cfg_fp); }

    FIL fp;
    if (f_open(&fp, tmp, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) { return; }
    UINT bw = 0;
    FRESULT wr = f_write(&fp, buf, len, &bw);
    FRESULT sy = f_sync(&fp);
    FRESULT cl = f_close(&fp);
    if (wr != FR_OK || bw != len || sy != FR_OK || cl != FR_OK) { f_unlink(tmp); return; }

    FILINFO fi;
    if (f_stat(tmp, &fi) != FR_OK || (uint32_t)fi.fsize != len) { f_unlink(tmp); return; }

    // re-close any read handle on dst before replace (safety)
    if (cfg_fp.obj.fs) { f_close(&cfg_fp); }

    // only replace config.ini after tmp fully written + synced + verified
    f_unlink(dst);
    if (f_rename(tmp, dst) != FR_OK) { f_unlink(tmp); return; }

    // ensure streaming state cleared; refresh read cache
    picostation::g_savingCfg = false;
    picostation::g_saveCfgLen = 0;
    __dmb();
    if (cfg_fp.obj.fs) { f_close(&cfg_fp); }
    f_open(&cfg_fp, dst, FA_READ);
    f_close(&cfg_fp);
}

uint16_t* __time_critical_func(DirectoryListing::readCfg)(void)
{
	UINT readed = 0;
	
	memset(s_transferBuf, 0, sizeof(s_transferBuf));
	
	if (!cfg_fp.obj.fs)
	{
		DEBUG_PRINT("readCfg: not found\n");
		s_transferBuf[0] = 'D' | ('E' << 8);
		s_transferBuf[1] = 'A' | ('D' << 8);
		return s_transferBuf;
	}
	
	f_lseek(&cfg_fp, 0);
	
	f_read(&cfg_fp, &s_transferBuf[138], 2048, &readed);
	s_transferBuf[0] = 'C' | ('F' << 8);
	s_transferBuf[1] = 'G' | ('1' << 8);
	s_transferBuf[2] = static_cast<uint16_t>(readed);
	
	DEBUG_PRINT("readCfg: readed %u\n", readed);
	
	return s_transferBuf;
}

struct __attribute__((packed)) PicoSysInfoPacket {
    char     magic[4];       // "SYS1"
    uint16_t structVer;      // 2
    uint16_t cpuClockMhz;    // RP2040/RP2350 sys clock in MHz
    int16_t  tempDeciC;      // Internal temp in 0.1 C (e.g. 385 = 38.5 C)
    uint8_t  chipId;         // 0=RP2040, 1=RP2350
    uint8_t  boardId;        // 0=PU-18, 1=PU-8
    uint8_t  overclockBuild; // 0=Stock, 1=OC
    uint8_t  scexRegion;     // 0=SCEA, 1=SCEE, 2=SCEI, 3=Universal
    uint8_t  sdPresent;      // 0/1
    uint8_t  sdFsType;       // 0=None, 1=FAT12, 2=FAT16, 3=FAT32, 4=exFAT
    uint32_t sdTotalMB;      // Total SD capacity in MB
    uint32_t sdUsedMB;       // Used SD space in MB (0xFFFFFFFF if unknown)
    uint8_t  flags;          // bit0=open-drain SCEX, bit1=SubQ CRC, bit2=LibCrypt SBI
    uint8_t  reserved[3];
    char     fwVersion[16];  // NUL-terminated firmware version
    uint16_t ramUsedKB;      // Live RP2040/RP2350 RAM used (static + heap + stack) in KB
    uint16_t ramTotalKB;     // Total SRAM in KB (264 RP2040 / 520 RP2350)
    uint16_t flashUsedKB;    // Firmware binary size in Flash (KB)
    uint16_t flashTotalKB;   // Total Flash capacity (KB)
};
static_assert(sizeof(PicoSysInfoPacket) == 52u, "PicoSysInfoPacket must be 52 bytes");

extern "C" {
extern char __flash_binary_start[];
extern char __flash_binary_end[];
extern char __end__[];
extern char __StackLimit[];
extern char __StackTop[];
}

static PicoSysInfoPacket s_sysInfo;

static inline uint16_t rdLe16(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

static inline uint32_t rdLe32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

static void probeSdUsageOnce(void)
{
    if (!sd_present || s_fatFS.fs_type == 0 || s_fatFS.n_fatent < 2u || s_fatFS.csize == 0u)
    {
        /* Do not cache a missing/unmounted SD state */
        s_sdUsageCached   = false;
        s_cachedSdTotalMB = 0;
        s_cachedSdUsedMB  = 0xFFFFFFFFu;
        return;
    }
    if (s_sdUsageCached) return;
    s_sdUsageCached   = true;
    s_cachedSdTotalMB = 0;
    s_cachedSdUsedMB  = 0xFFFFFFFFu;

    /* FatFS stores n_fatent = nclst + 2 for FAT12, FAT16, FAT32, AND exFAT (ff.c:3475) */
    const uint32_t totalClst = static_cast<uint32_t>(s_fatFS.n_fatent - 2u);
    const uint64_t totalSectors = static_cast<uint64_t>(totalClst) * static_cast<uint64_t>(s_fatFS.csize);
    s_cachedSdTotalMB = static_cast<uint32_t>(totalSectors / 2048ull);

    uint8_t sec[512];
    if (s_fatFS.fs_type == FS_FAT32)
    {
        if (disk_read(sec, s_fatFS.volbase, 1, NULL, 0) == RES_OK)
        {
            const uint16_t fsiSec = rdLe16(sec + 48);
            if (fsiSec >= 1u && fsiSec < 64u &&
                disk_read(sec, s_fatFS.volbase + fsiSec, 1, NULL, 0) == RES_OK)
            {
                if (rdLe32(sec + 0) == 0x41615252u &&
                    rdLe32(sec + 484) == 0x61417272u &&
                    rdLe32(sec + 508) == 0xAA550000u)
                {
                    const uint32_t freeClst = rdLe32(sec + 488);
                    if (freeClst != 0xFFFFFFFFu && freeClst <= totalClst)
                    {
                        const uint32_t usedClst = totalClst - freeClst;
                        const uint64_t usedSectors = static_cast<uint64_t>(usedClst) * static_cast<uint64_t>(s_fatFS.csize);
                        s_cachedSdUsedMB = static_cast<uint32_t>(usedSectors / 2048ull);
                    }
                }
            }
        }
    }
#if FF_FS_EXFAT
    else if (s_fatFS.fs_type == FS_EXFAT && s_fatFS.bitbase != 0)
    {
        const uint32_t bitmapBytes   = (totalClst + 7u) / 8u;
        const uint32_t bitmapSectors = (bitmapBytes + 511u) / 512u;
        if (bitmapSectors <= 8192u)
        {
            uint32_t usedClst = 0;
            uint32_t remClst  = totalClst;
            bool ok = true;
            for (uint32_t s = 0; s < bitmapSectors && remClst > 0u; s++)
            {
                if (disk_read(sec, s_fatFS.bitbase + s, 1, NULL, 0) != RES_OK)
                {
                    ok = false;
                    break;
                }
                const uint32_t bytesInSec = (remClst >= 4096u) ? 512u : ((remClst + 7u) / 8u);
                for (uint32_t i = 0; i < bytesInSec; i++)
                {
                    uint8_t b = sec[i];
                    if (remClst < 8u)
                    {
                        b &= static_cast<uint8_t>((1u << remClst) - 1u);
                        usedClst += static_cast<uint32_t>(__builtin_popcount(b));
                        remClst = 0;
                        break;
                    }
                    usedClst += static_cast<uint32_t>(__builtin_popcount(b));
                    remClst -= 8u;
                }
            }
            if (ok)
            {
                const uint64_t usedSectors = static_cast<uint64_t>(usedClst) * static_cast<uint64_t>(s_fatFS.csize);
                s_cachedSdUsedMB = static_cast<uint32_t>(usedSectors / 2048ull);
            }
        }
    }
#endif
}

void __time_critical_func(DirectoryListing::openSysInfo)(void)
{
    memset(&s_sysInfo, 0, sizeof(s_sysInfo));
    memcpy(s_sysInfo.magic, "SYS1", 4);
    s_sysInfo.structVer = 2u;
    s_sysInfo.cpuClockMhz = static_cast<uint16_t>(clock_get_hz(clk_sys) / 1000000u);

    // Exact live RP2040/RP2350 SRAM & Flash usage from Pico SDK linker symbols + newlib heap
    {
        constexpr uintptr_t kSramBase = 0x20000000u;
        const uintptr_t totalRamBytes = (reinterpret_cast<uintptr_t>(__StackTop) > kSramBase)
                                            ? (reinterpret_cast<uintptr_t>(__StackTop) - kSramBase)
                                            : (264u * 1024u);
        const uintptr_t staticBytes = (reinterpret_cast<uintptr_t>(__end__) > kSramBase)
                                          ? (reinterpret_cast<uintptr_t>(__end__) - kSramBase)
                                          : 0u;
        const uintptr_t stackBytes = (reinterpret_cast<uintptr_t>(__StackTop) > reinterpret_cast<uintptr_t>(__StackLimit))
                                         ? (reinterpret_cast<uintptr_t>(__StackTop) - reinterpret_cast<uintptr_t>(__StackLimit))
                                         : 0u;
        const struct mallinfo mi = mallinfo();
        const uintptr_t heapBytes = (mi.uordblks > 0) ? static_cast<uintptr_t>(mi.uordblks) : 0u;
        uintptr_t usedRamBytes = staticBytes + heapBytes + stackBytes;
        if (usedRamBytes > totalRamBytes) usedRamBytes = totalRamBytes;

        s_sysInfo.ramTotalKB = static_cast<uint16_t>(totalRamBytes / 1024u);
        s_sysInfo.ramUsedKB  = static_cast<uint16_t>((usedRamBytes + 512u) / 1024u);

        const uintptr_t flashUsedBytes = (reinterpret_cast<uintptr_t>(__flash_binary_end) > reinterpret_cast<uintptr_t>(__flash_binary_start))
                                             ? (reinterpret_cast<uintptr_t>(__flash_binary_end) - reinterpret_cast<uintptr_t>(__flash_binary_start))
                                             : 0u;
        s_sysInfo.flashUsedKB = static_cast<uint16_t>((flashUsedBytes + 512u) / 1024u);
#ifdef PICO_FLASH_SIZE_BYTES
        s_sysInfo.flashTotalKB = static_cast<uint16_t>(PICO_FLASH_SIZE_BYTES / 1024u);
#else
        s_sysInfo.flashTotalKB = 2048u;
#endif
    }

    if (!s_adcTempInit)
    {
        adc_init();
        adc_set_temp_sensor_enabled(true);
        s_adcTempInit = true;
    }
#ifdef ADC_TEMPERATURE_CHANNEL_NUM
    adc_select_input(ADC_TEMPERATURE_CHANNEL_NUM);
#else
    adc_select_input(4u);
#endif
    (void)adc_read(); // discard first sample after channel switch
    uint32_t rawSum = 0;
    for (int i = 0; i < 4; i++)
    {
        rawSum += adc_read();
    }
    const uint32_t rawAvg = rawSum >> 2;
    // RP2040/RP2350 datasheet: T = 27 - (V - 0.706) / 0.001721 (Vref = 3.3V, 12-bit ADC)
    const uint64_t voltageUv = (static_cast<uint64_t>(rawAvg) * 3300000ull) / 4096ull;
    const int64_t diffUv = static_cast<int64_t>(voltageUv) - 706000ll;
    int32_t deciC = 270 - static_cast<int32_t>((diffUv * 10ll) / 1721ll);
    if (deciC < -400) deciC = -400;
    if (deciC > 1250) deciC = 1250;
    s_sysInfo.tempDeciC = static_cast<int16_t>(deciC);

#if defined(PICO_RP2350)
    s_sysInfo.chipId = 1u;
#else
    s_sysInfo.chipId = 0u;
#endif

#if defined(PICOSTATION_MAINBOARD_PU8)
    s_sysInfo.boardId = 1u;
#else
    s_sysInfo.boardId = 0u;
#endif

#if defined(PICOSTATION_OVERCLOCK)
    s_sysInfo.overclockBuild = 1u;
#else
    s_sysInfo.overclockBuild = 0u;
#endif

#ifdef PICOSTATION_SCEX_REGION
    s_sysInfo.scexRegion = static_cast<uint8_t>(PICOSTATION_SCEX_REGION);
#else
    s_sysInfo.scexRegion = 3u;
#endif

    uint8_t flags = (1u << 2); // LibCrypt .sbi/.lsd hardware emulation always active
#if defined(PICOSTATION_SCEX_OPEN_DRAIN)
    flags |= (1u << 0);
#endif
#if defined(PICOSTATION_SUBQ_CRC)
    flags |= (1u << 1);
#endif
    s_sysInfo.flags = flags;

    probeSdUsageOnce();
    s_sysInfo.sdPresent = sd_present ? 1u : 0u;
    s_sysInfo.sdFsType  = sd_present ? static_cast<uint8_t>(s_fatFS.fs_type) : 0u;
    s_sysInfo.sdTotalMB = s_cachedSdTotalMB;
    s_sysInfo.sdUsedMB  = s_cachedSdUsedMB;

    strncpy(s_sysInfo.fwVersion, "2.4", sizeof(s_sysInfo.fwVersion) - 1u);
}

uint16_t* __time_critical_func(DirectoryListing::readSysInfo)(void)
{
    memset(s_transferBuf, 0, sizeof(s_transferBuf));
    memcpy(s_transferBuf, &s_sysInfo, sizeof(s_sysInfo));
    return s_transferBuf;
}

}  // namespace picostation

