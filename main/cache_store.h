/* Flash cache for the last dashboard layout and card data (the "cache" partition), so the
 * board shows them right after booting, before Wi-Fi and HA answer. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { CACHE_LAYOUT, CACHE_DATA, CACHE_AREAS };

/* Each area holds two slots (the newest valid one wins). The grid layout (ThingPulse, AMOLED 1.8) is
 * bigger and those boards' partition tables have a bigger "cache" (partitions.thingpulse.csv,
 * partitions.amoled.csv). */
#include "sdkconfig.h"
#ifdef CONFIG_HA_SCREEN_GRID
#define CACHE_LAYOUT_SLOT 0x10000   /* 2 x 64 KB at 0 */
#define CACHE_DATA_SLOT   0x18000   /* 2 x 96 KB after it */
#define CACHE_DATA_OFF    0x20000
#else
#define CACHE_LAYOUT_SLOT 0x4000    /* 2 x 16 KB at 0 */
#define CACHE_DATA_SLOT   0x10000   /* 2 x 64 KB at 64 KB (as before) */
#define CACHE_DATA_OFF    0x10000
#endif

/* The newest valid blob of an area (malloc'd, caller frees) and the tag saved with it;
 * NULL when there is none */
void *cache_read(int area, size_t *len, uint32_t *tag);

/* Saves a blob (skipped when it equals the newest one). False on failure. */
bool cache_write(int area, const void *data, size_t len, uint32_t tag);

bool cache_available(void);   /* false: the partition table has no "cache" partition */
