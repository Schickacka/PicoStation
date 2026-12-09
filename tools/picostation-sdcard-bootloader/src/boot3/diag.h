/* SPDX-License-Identifier: 0BSD */
#pragma once
#include <stdbool.h>
#include <stdint.h>
void diag_init(void);
void diag(unsigned int code);
void fatal(unsigned int code);
