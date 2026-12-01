/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* MS-1: the SDK build verifies that the sealed runtime's Bluetooth/BLE and project hooks are present in the
 * linked image.  MS-1 does not use them, but --gc-sections drops them unless something references them, so
 * keep their addresses live.  Nothing here is ever called. */
#include <stdint.h>
extern char fm1_ble_set_role[], fm1_ble_scan[], fm1_ble_connect[], fm1_ble_disconnect[], fm1_ble_forget_bonds[],
    fm1_ble_get_status[], fm1_ble_get_device[], fm1_bluetooth_configure[], fm1_bluetooth_get_status[],
    groove_tuning_capture[], groove_tuning_apply[], groove_project_apply_edit[], groove_audio_stats[];
static volatile uintptr_t ms1_keep_sink;
volatile int ms1_keep_enable;  /* always 0 */
void ms1_keep_runtime(void)
{
    if (!ms1_keep_enable) return;
    ms1_keep_sink = (uintptr_t)fm1_ble_set_role ^ (uintptr_t)fm1_ble_scan ^ (uintptr_t)fm1_ble_connect ^
                    (uintptr_t)fm1_ble_disconnect ^ (uintptr_t)fm1_ble_forget_bonds ^ (uintptr_t)fm1_ble_get_status ^
                    (uintptr_t)fm1_ble_get_device ^ (uintptr_t)fm1_bluetooth_configure ^
                    (uintptr_t)fm1_bluetooth_get_status ^ (uintptr_t)groove_tuning_capture ^
                    (uintptr_t)groove_tuning_apply ^ (uintptr_t)groove_project_apply_edit ^ (uintptr_t)groove_audio_stats;
}
