/* SPDX-License-Identifier: AGPL-3.0-or-later
 * The file in RAM between gyrotap.c and its reader. One writer; a reader takes slots older than n. */
#ifndef GYROTAP_H
#define GYROTAP_H
#include <stdint.h>
#define TAP_SLOTS 1024
#define TAP_LEN 520
typedef struct { int64_t at; uint32_t len; uint32_t pad; uint8_t d[TAP_LEN]; } tap_slot;      /* at: us, CLOCK_BOOTTIME */
typedef struct { uint32_t n, clients; uint8_t pad[56]; tap_slot s[TAP_SLOTS]; } tap_ring;
#endif
