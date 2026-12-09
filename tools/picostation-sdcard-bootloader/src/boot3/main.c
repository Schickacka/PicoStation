/* SPDX-License-Identifier: 0BSD */
/*
 * PicoStation SD Card Bootloader — Stage 3 (RP2040)
 *
 * Boot chain:
 *   ROM stage1 -> modified stage2 @0x10000000 (256 B) -> stage3 @0x101F0000
 *   -> PicoStation app @0x10000100
 *
 * Stage 3 scans SD:/UPDATE directory for *.uf2, validates RP2040 UF2, programs flash while
 *   - preserving the custom stage 2 bootloader at 0x10000000, and
 *   - NEVER erasing/programming the last 64 KB (0x101F0000..0x101FFFFF),
 * then renames the consumed UF2 to *.done (or deletes it) and reboots via watchdog.
 *
 * Base: tools/pico-sdcard-bootloader-main (0BSD). PicoStation pins + UPDATE scan.
 */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <boot/uf2.h>
#include <hardware/flash.h>
#include <hardware/sync.h>
#include <hardware/watchdog.h>
#include <pico/stdlib.h>

#include "diag.h"
#include "flash.h"
#include "transport.h"
#include "vector_table.h"

#define PICOSTATION_BOOTLOADER_SIZE   (64u * 1024u)
#define PROG_AREA_BEGIN               (XIP_BASE)
#define PROG_AREA_END                 (XIP_BASE + PICO_FLASH_SIZE_BYTES - PICOSTATION_BOOTLOADER_SIZE)
#define APP_VECTOR_TABLE_ADDR         VECTOR_TABLE_ADDR
#define FLASH_END                     (XIP_BASE + PICO_FLASH_SIZE_BYTES)
#define PROTECTED_SECTOR_FIRST        ((PROG_AREA_END - XIP_BASE) / FLASH_SECTOR_SIZE)

#define UF2_BLOCK_SIZE                512u

#define FATAL_INVALID_UF2   1u
#define FATAL_FLASH_FAILED  2u
#define FATAL_NO_SD         3u

/* Block targeting stage 2 or the protected last 64 KB is ignored (kept intact). */
static bool block_is_protected(const struct uf2_block *b) {
    uint32_t addr = b->target_addr;
    if (addr == XIP_BASE) return true;                    /* stage 2 slot */
    if (addr >= PROG_AREA_END) return true;               /* last 64 KB + beyond */
    if (addr + b->payload_size > PROG_AREA_END) return true; /* would spill into protected */
    if (addr + b->payload_size > FLASH_END) return true;
    return false;
}

static bool block_is_app(const struct uf2_block *b) {
    return b->target_addr >= APP_VECTOR_TABLE_ADDR && !block_is_protected(b);
}

static bool block_valid(const struct uf2_block *b) {
    if (b->magic_start0 != UF2_MAGIC_START0) return false;
    if (b->magic_start1 != UF2_MAGIC_START1) return false;
    if (b->magic_end != UF2_MAGIC_END) return false;
    if ((b->flags & UF2_FLAG_FAMILY_ID_PRESENT) == 0) return false;
    if (b->file_size != RP2040_FAMILY_ID) return false;   /* family id */
    if ((b->flags & UF2_FLAG_NOT_MAIN_FLASH) != 0) return false;
    if ((b->target_addr % FLASH_PAGE_SIZE) != 0) return false;
    if (b->payload_size != FLASH_PAGE_SIZE) return false;
    if (block_is_protected(b)) return true;               /* valid but skipped */
    /* app blocks must land inside the writable program area */
    if (b->target_addr < APP_VECTOR_TABLE_ADDR) return false;
    return true;
}

struct scan_result {
    uint32_t sector_first;
    uint32_t sector_last;   /* inclusive */
    bool     has_sectors;
    bool     has_vector_table;
    bool     is_different;
    bool     valid;
    uint32_t total_blocks;
    uint32_t seen_app;
    uint32_t app_blocks;
};

#define UF2_CHUNK_BLOCKS              8u
static uint8_t s_ioBuf[UF2_CHUNK_BLOCKS * UF2_BLOCK_SIZE];

static void scan_pass(uint32_t size, struct scan_result *r) {
    memset(r, 0, sizeof(*r));
    r->sector_first = 0xFFFFFFFFu;
    r->valid = true;

    if (size == 0u || (size % UF2_BLOCK_SIZE) != 0u) {
        r->valid = false;
        return;
    }

    uint32_t blocks = size / UF2_BLOCK_SIZE;
    r->total_blocks = blocks;

    uint32_t idx = 0;
    while (idx < blocks) {
        uint32_t remain = blocks - idx;
        uint32_t batch = remain > UF2_CHUNK_BLOCKS ? UF2_CHUNK_BLOCKS : remain;
        size_t want = (size_t)batch * UF2_BLOCK_SIZE;
        size_t got = transport_read_next(s_ioBuf, want);
        if (got != want) {
            r->valid = false;
            return;
        }

        for (uint32_t k = 0; k < batch; k++, idx++) {
            const struct uf2_block *b = (const struct uf2_block *)(s_ioBuf + (size_t)k * UF2_BLOCK_SIZE);
            if (!block_valid(b)) { r->valid = false; continue; }
            /* whole-file UF2 integrity BEFORE any flash erase */
            if (b->num_blocks != blocks) { r->valid = false; }
            if (b->block_no != idx) { r->valid = false; }
            if (!block_is_app(b)) continue;    /* ignore stage2 + protected + below-app */

            uint32_t start_addr = b->target_addr;
            uint32_t start_sector = (start_addr - XIP_BASE) / FLASH_SECTOR_SIZE;
            uint32_t end_sector = (start_addr + b->payload_size - XIP_BASE - 1) / FLASH_SECTOR_SIZE;
            if (start_sector >= PROTECTED_SECTOR_FIRST) continue;

            if (!r->has_sectors || start_sector < r->sector_first) r->sector_first = start_sector;
            if (!r->has_sectors || end_sector > r->sector_last) r->sector_last = end_sector;
            r->has_sectors = true;
            r->app_blocks++;

            /* has_vector_table: page at app vector table holds valid SP/PC. */
            if (start_addr == APP_VECTOR_TABLE_ADDR) {
                r->has_vector_table = check_vector_table((const volatile uint32_t *)b->data);
            }
            /* is_different vs current flash. */
            if (memcmp((const void *)(uintptr_t)start_addr, b->data, FLASH_PAGE_SIZE) != 0) {
                r->is_different = true;
            }
        }
    }
    /* clamp protected sector */
    if (r->has_sectors && r->sector_last >= PROTECTED_SECTOR_FIRST) {
        r->sector_last = PROTECTED_SECTOR_FIRST - 1u;
    }
}

static void update_firmware(const char *path) {
    uint32_t size = 0;
    if (!transport_open(path, &size)) fatal(FATAL_INVALID_UF2);

    struct scan_result scan;
    scan_pass(size, &scan);

    if (!scan.valid || scan.app_blocks == 0 || !scan.has_vector_table || !scan.has_sectors) {
        transport_close();
        fatal(FATAL_INVALID_UF2);
    }

    if (scan.is_different) {
        if (!transport_rewind()) {
            transport_close();
            fatal(FATAL_INVALID_UF2);
        }

        /* backup stage 2 before erasing sector 0 */
        uint8_t boot2_backup[FLASH_PAGE_SIZE];
        memcpy(boot2_backup, (const void *)XIP_BASE, FLASH_PAGE_SIZE);

        /* erase sectors touched by app, NEVER the protected last 64 KB */
        uint32_t s_first = scan.sector_first;
        uint32_t s_last = scan.sector_last;
        if (s_last >= PROTECTED_SECTOR_FIRST) s_last = PROTECTED_SECTOR_FIRST - 1u;

        uint32_t irq = save_and_disable_interrupts();
        for (uint32_t s = s_first; s <= s_last; s++) {
            flash_range_erase(s * FLASH_SECTOR_SIZE, FLASH_SECTOR_SIZE);
        }
        /* restore custom stage 2 */
        flash_range_program(0, boot2_backup, FLASH_PAGE_SIZE);
        restore_interrupts(irq);

        /* pass 2: sequential buffered read of UF2 and program app pages */
        uint32_t blocks = scan.total_blocks;
        bool ok = true;
        uint32_t idx = 0;
        while (idx < blocks) {
            uint32_t remain = blocks - idx;
            uint32_t batch = remain > UF2_CHUNK_BLOCKS ? UF2_CHUNK_BLOCKS : remain;
            size_t want = (size_t)batch * UF2_BLOCK_SIZE;
            size_t got = transport_read_next(s_ioBuf, want);
            if (got != want) { ok = false; break; }

            for (uint32_t k = 0; k < batch; k++, idx++) {
                const struct uf2_block *b = (const struct uf2_block *)(s_ioBuf + (size_t)k * UF2_BLOCK_SIZE);
                if (!block_valid(b)) continue;
                if (!block_is_app(b)) continue;
                uint32_t offs = b->target_addr - XIP_BASE;
                if (offs < 0x100u) continue;                 /* never write stage2 */
                if (b->target_addr >= PROG_AREA_END) continue;
                uint32_t irq2 = save_and_disable_interrupts();
                flash_range_program(offs, b->data, FLASH_PAGE_SIZE);
                restore_interrupts(irq2);
                if (memcmp((const void *)(uintptr_t)b->target_addr, b->data, FLASH_PAGE_SIZE) != 0) ok = false;
            }
        }
        if (!ok) {
            transport_close();
            fatal(FATAL_FLASH_FAILED);
        }
    }

    transport_close();
    /* Delete consumed UF2 so it isn't re-applied on next boot. */
    if (!transport_mark_done(path)) diag(99);
}

static void run_firmware(void) {
    diag(0);
    watchdog_enable(0, true);
    while (true) busy_wait_at_least_cycles(0xffffffff);
}

int main(void) {
    if (watchdog_enable_caused_reboot()) {
        watchdog_hw->scratch[4] = 0;
        if (!check_vector_table(vector_table)) { diag_init(); fatal(FATAL_FLASH_FAILED); }
        extern void vector_into_flash(uint32_t);
        vector_into_flash(APP_VECTOR_TABLE_ADDR);
    }

    diag_init();
    transport_init();

    for (;;) {
        char path[256];
        if (transport_find_uf2(path, sizeof(path))) {
            update_firmware(path);
            run_firmware();
        }
        if (check_vector_table(vector_table)) run_firmware();
        diag(1);
        sleep_ms(250);
    }
}
