/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * FM-2000: software dimming for the multiplexed panel LEDs.
 * The scan interrupt lights one column of LEDs at a time.  Eight consecutive scans form one brightness frame: a LED at level L (0 off .. 8 full) is lit in L of the
 * eight scans, so level 8 is the normal full brightness (level 1 = 12.5%).  One table per phase holds, for every column, the mask of the LEDs lit in that phase.
 * Plain C with no hardware access, so the logic is tested on the host. */
#pragma once
#include <stdint.h>
enum { FM1_LED_PHASES = 8, FM1_LED_COLS = 11 };
static inline void fm1_ledpwm_set(volatile uint8_t *table, unsigned column, unsigned mask, unsigned level)   /* table: FM1_LED_PHASES * FM1_LED_COLS bytes */
{
    if (column >= FM1_LED_COLS) return;
    for (unsigned phase = 0; phase < FM1_LED_PHASES; ++phase) {
        const uint8_t value = table[phase * FM1_LED_COLS + column];
        table[phase * FM1_LED_COLS + column] = (uint8_t)(level > phase ? (value | mask) : (value & ~mask));
    }
}
static inline unsigned fm1_ledpwm_bits(const volatile uint8_t *table, unsigned frame, unsigned column)   /* the LEDs of a column that are lit in this scan */
{
    return table[(frame & (FM1_LED_PHASES - 1U)) * FM1_LED_COLS + column];
}
