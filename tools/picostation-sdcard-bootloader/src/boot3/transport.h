/* SPDX-License-Identifier: 0BSD */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PC_NAME "0:"
#define UPDATE_DIR PC_NAME "UPDATE"

/* Mount SD and select a `*.uf2` inside UPDATE/ (if any).
 * Returns true and fills `outPath` (FatFS path) when a candidate is found. */
bool transport_find_uf2(char *outPath, size_t outCap);

/* Fast sequential file streaming (single f_open, no per-block f_lseek). */
bool transport_open(const char *path, uint32_t *sizeOut);
size_t transport_read_next(void *dst, size_t size);
bool transport_rewind(void);
void transport_close(void);

/* Reinitialize + remount transport. */
void transport_init(void);

/* After successful flash: delete `path` cleanly so updates are never re-applied. */
bool transport_mark_done(const char *path);
