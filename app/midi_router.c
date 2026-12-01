/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* MS-1: SDK MIDI hooks.  This file must keep the name app/midi_router.c: Build.ps1 compiles that name without
 * LTO, and only a native object can override the sealed library's weak fm1_app_* defaults. */
#include <stddef.h>
#include <stdint.h>
#include "ms1/ms1_app.h"

void fm1_app_midi_received(unsigned source, const uint8_t *m, size_t n) { ms1_app_midi_in(source, m, n); }
void fm1_app_sysex(const uint8_t *m, size_t n) { ms1_app_sysex_in(m, n); }
