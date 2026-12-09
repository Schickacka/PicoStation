/* SPDX-License-Identifier: 0BSD */
/* PicoStation SD transport: scan UPDATE/ for *.uf2 on SPI1 microSD (mode 3).
 *
 * SPI pins (RP2040 GPIO) — verified vs boards/picostation_pico1.cmake:
 *   MISO=8 (SD_MISO), CS=9 (SD_CS), SCK=10 (SD_SCK), MOSI=11 (SD_MOSI), SPI1.
 */
#include "transport.h"

#include <stdio.h>
#include <string.h>

#include <pico/stdlib.h>

/* SPI/FatFS (no-OS-FatFS-SD-SPI-RPi-Pico) */
#include <ff.h>
#include <diskio.h>
#include <f_util.h>
#include <hw_config.h>
#include <rtc.h>

#define BOOTLOADER_SD_SPI          1
#define BOOTLOADER_SD_SPI_RX_PIN   8   /* SD_MISO */
#define BOOTLOADER_SD_SPI_CSN_PIN  9   /* SD_CS   */
#define BOOTLOADER_SD_SPI_SCK_PIN  10  /* SD_SCK  */
#define BOOTLOADER_SD_SPI_TX_PIN   11  /* SD_MOSI */
#define BOOTLOADER_SD_BAUD_RATE    12500000
#define BOOTLOADER_SD_DETECT_PIN   0
#define BOOTLOADER_SD_USE_DETECT   false

static spi_t spis[] = {{
    .hw_inst    = __CONCAT(spi, BOOTLOADER_SD_SPI),
    .miso_gpio  = BOOTLOADER_SD_SPI_RX_PIN,
    .mosi_gpio  = BOOTLOADER_SD_SPI_TX_PIN,
    .sck_gpio   = BOOTLOADER_SD_SPI_SCK_PIN,
    .baud_rate  = BOOTLOADER_SD_BAUD_RATE
}};

static sd_card_t sd_cards[] = {{
    .pcName = PC_NAME,
    .spi = &spis[0],
    .ss_gpio = BOOTLOADER_SD_SPI_CSN_PIN,
    .card_detect_gpio = BOOTLOADER_SD_DETECT_PIN,
    .use_card_detect = BOOTLOADER_SD_USE_DETECT
}};

size_t sd_get_num(void) { return count_of(sd_cards); }
sd_card_t *sd_get_by_num(size_t num) { return num < sd_get_num() ? &sd_cards[num] : NULL; }
size_t spi_get_num(void) { return count_of(spis); }
spi_t *spi_get_by_num(size_t num) { return num < spi_get_num() ? &spis[num] : NULL; }

static bool s_mounted = false;

void transport_init(void) { time_init(); }

static bool transport_mount(void) {
    sd_card_t *pSd = sd_get_by_num(0);
    if (s_mounted && pSd->mounted && !pSd->sd_test_com(pSd)) {
        f_unmount(pSd->pcName);
        pSd->mounted = false;
        s_mounted = false;
    }
    if (s_mounted && pSd->mounted) return true;
    if (f_mount(&pSd->fatfs, pSd->pcName, 1) != FR_OK) {
        pSd->m_Status |= STA_NOINIT;
        pSd->mounted = false;
        s_mounted = false;
        return false;
    }
    pSd->mounted = true;
    s_mounted = true;
    return true;
}

static bool ends_with_uf2(const char *name) {
    size_t n = strlen(name);
    if (n < 4) return false;
    const char *e = name + n - 4;
    return (e[0] == '.') &&
           (e[1] == 'u' || e[1] == 'U') &&
           (e[2] == 'f' || e[2] == 'F') &&
           (e[3] == '2');
}

static bool ends_with_done(const char *name) {
    size_t n = strlen(name);
    return n >= 5 && strcmp(name + n - 5, ".done") == 0;
}

bool transport_find_uf2(char *outPath, size_t outCap) {
    if (!transport_mount()) return false;

    DIR dir;
    if (f_opendir(&dir, UPDATE_DIR) != FR_OK) return false;

    bool found = false;
    FILINFO fno;
    while (f_readdir(&dir, &fno) == FR_OK && fno.fname[0] != 0) {
        if (fno.fattrib & AM_DIR) continue;
#ifdef AM_HID
        if (fno.fattrib & AM_HID) continue;             /* hidden */
#endif
        if (fno.fname[0] == '.') continue;              /* hidden + macOS AppleDouble ._*.uf2 */
        if (!ends_with_uf2(fno.fname)) continue;        /* only *.uf2; skip .uf2.done, ._*.uf2 */
        if (ends_with_done(fno.fname)) continue;
        /* Skip zero-length candidates. */
        if (fno.fsize == 0) continue;
        int len = snprintf(outPath, outCap, UPDATE_DIR "/%s", fno.fname);
        if (len > 0 && (size_t)len < outCap) found = true;
        break;
    }
    f_closedir(&dir);
    return found;
}

static FIL s_uf2File;
static bool s_uf2Open = false;

bool transport_open(const char *path, uint32_t *sizeOut) {
    transport_close();
    if (f_open(&s_uf2File, path, FA_READ | FA_OPEN_EXISTING) != FR_OK) {
        return false;
    }
    s_uf2Open = true;
    if (sizeOut) *sizeOut = (uint32_t)f_size(&s_uf2File);
    return true;
}

size_t transport_read_next(void *dst, size_t size) {
    if (!s_uf2Open) return 0;
    UINT br = 0;
    if (f_read(&s_uf2File, dst, (UINT)size, &br) != FR_OK) return 0;
    return (size_t)br;
}

bool transport_rewind(void) {
    if (!s_uf2Open) return false;
    return f_lseek(&s_uf2File, 0) == FR_OK;
}

void transport_close(void) {
    if (s_uf2Open) {
        f_close(&s_uf2File);
        s_uf2Open = false;
    }
}

bool transport_mark_done(const char *path) {
    transport_close();
    return f_unlink(path) == FR_OK;
}
