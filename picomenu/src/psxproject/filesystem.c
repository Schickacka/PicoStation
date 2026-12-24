#include "filesystem.h"
#include "stdbool.h"
#include "cdrom.h"
#include "stdio.h"
#include "../logging.h"
#include "string.h"

#if DEBUG_FS
#define DEBUG_PRINT(...) printf(__VA_ARGS__)
#else
#define DEBUG_PRINT(...) while (0)
#endif

// Internal global variable for this lib. Hides away the rootDirData for internal use.
uint8_t rootDirData[2048];
static uint32_t s_rootDirLba  = 0;
static uint32_t s_rootDirSize = 0;

static char fsAsciiLower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static bool isoNameMatch(const char *entryName, const char *query) {
    if (!entryName || !query) return false;
    size_t elen = strlen(entryName);
    size_t qlen = strlen(query);
    if (elen >= 2u && entryName[elen - 2u] == ';' && entryName[elen - 1u] == '1') {
        elen -= 2u;
    }
    if (qlen >= 2u && query[qlen - 2u] == ';' && query[qlen - 1u] == '1') {
        qlen -= 2u;
    }
    if (elen != qlen) return false;
    for (size_t i = 0; i < elen; i++) {
        if (fsAsciiLower(entryName[i]) != fsAsciiLower(query[i])) {
            return false;
        }
    }
    return true;
}

static bool scanDirSector(uint8_t *sectorBuf, const char *filename, DirectoryEntry *out) {
    DirectoryEntry tmp;
    uint8_t recLen;
    int offset = 0;
    while (offset < 2048) {
        if (parseDirRecord(&sectorBuf[offset], (uint32_t)(2048 - offset), &recLen, &tmp)) {
            break;
        }
        offset += recLen;
        DEBUG_PRINT(" Read file name: %s\t| %s\n", tmp.name, isoNameMatch(tmp.name, filename) ? "True" : "False");
        if (isoNameMatch(tmp.name, filename)) {
            if (out) *out = tmp;
            return true;
        }
    }
    return false;
}

static bool findInRootDir(const char *filename, DirectoryEntry *out) {
    if (scanDirSector(rootDirData, filename, out)) {
        return true;
    }
    if (s_rootDirSize <= 2048u || s_rootDirLba == 0u) {
        return false;
    }
    uint32_t numSectors = (s_rootDirSize + 2047u) / 2048u;
    if (numSectors > 16u) numSectors = 16u;
    uint8_t secBuf[2048];
    for (uint32_t s = 1u; s < numSectors; s++) {
        startCDROMRead(s_rootDirLba + s, secBuf, 1, 2048, true, true);
        if (!waitingForInt5) {
            return false;
        }
        if (scanDirSector(secBuf, filename, out)) {
            return true;
        }
    }
    return false;
}


int initFilesystem(void){
	return getRootDirData(&rootDirData);
}

// Reads specifically the LBA that points to the root directory.
// You must pass it a pointer to the pvdSector data.
// It sets the LBA and returns the size of the directory.
uint32_t getRootDirLba(uint8_t *pvdSector, uint32_t *LBA){
    *LBA = int32_LM(pvdSector, 158);
    uint32_t size = int32_LM(pvdSector, 166);
    return size;
}

// Get the name, length, and LBA of a directory record.
// Returns 1 if it is the end of the directory list.
int parseDirRecord(uint8_t *dataSector, uint32_t remaining, uint8_t *recordLength, DirectoryEntry *directoryEntry){
    if (remaining < 1) return 1; // End of list
    *recordLength = dataSector[0];
    if(*recordLength < 1 || *recordLength > remaining){
        return 1; // End of list / truncated record
    }
    if(*recordLength < 34){
        return 1; // too small to hold flags + name length
    }
    {
        uint8_t nl = dataSector[32];
        if (33u + nl > *recordLength) return 1; // truncated name
    }
    directoryEntry->lba = int32_LM(dataSector, 2);
    directoryEntry->length = int32_LM(dataSector, 10);
    if(dataSector[33] == 0x00){
        directoryEntry->name[0] = '.';
        directoryEntry->name[1] = '\0';
        return 0; // Working Dir
    }
    if(dataSector[33] == 0x01){
        directoryEntry->name[0] = '.';
        directoryEntry->name[1] = '.';
        directoryEntry->name[2] = '\0';
        return 0; // Parent Dir
    }
    uint8_t nameLen = dataSector[32];
    if (nameLen > 254u) nameLen = 254u;
    __builtin_memcpy(directoryEntry->name, &dataSector[33], nameLen);
    directoryEntry->name[nameLen] = '\0';
    return 0;
}


// Gets the first 2048 bytes of the root directory and records its full LBA/size
int getRootDirData(void *rootDirData){
   uint8_t buffer[2048];
   uint32_t rootDirLBA;

   s_rootDirLba  = 0;
   s_rootDirSize = 0;

   // Read the PVD sector into ram
   startCDROMRead(
      16,
      buffer,
      sizeof(buffer) / 2048,
      2048,
      true,
      true
   );
   if (!waitingForInt5) {
      return -1;
   }

	if (strncmp((char *) &buffer[8], "PLAYSTATION", 11))
	{
		return -1;
	}
   // Get the LBA and byte size for the root directory.
   uint32_t dirSize = getRootDirLba(buffer, &rootDirLBA);

   // Read the first sector of the root directory.
   startCDROMRead(
      rootDirLBA,
      rootDirData,
      1,
      2048,
      true,
      true
   );
   if (!waitingForInt5) {
      return -1;
   }

   s_rootDirLba  = rootDirLBA;
   s_rootDirSize = dirSize;
	return 0;
}

#include <stdio.h>

/// @brief Get the LBA to the file with a given filename in the root directory.
/// @param filename String containing the filename of the requested file.
/// @return LBA to file or 0 if not found.
uint32_t getLbaToFile(const char *filename){
    DirectoryEntry directoryEntry;
    if (findInRootDir(filename, &directoryEntry)) {
        return directoryEntry.lba;
    }
    return 0;
}

bool getFileInfo(const char *filename, DirectoryEntry *output){
    if (initFilesystem() != 0) {
        return false;
    }
    return findInRootDir(filename, output);
}
