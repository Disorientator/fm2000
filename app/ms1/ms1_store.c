/* MS-1 program storage.  Written for this project; uses only the public FM-1 SDK flash API. */
#include "ms1_store.h"
#include "fm1.h"
#include <string.h>
#include "ms1_size.h"

enum { RECORD = 256, PER_SECTOR = FM1_FLASH_SECTOR_BYTES / RECORD, SECTORS = MS1_SLOTS / PER_SECTOR };
static uint8_t image[FM1_FLASH_SECTOR_BYTES];
static int cached = -1;
static uint8_t dirty;
static uint32_t changed_at;

MS1_SZ uint16_t ms1_crc16(const uint8_t *d, unsigned n) {
    uint16_t crc = 0xFFFF;
    while (n--) {
        crc ^= (uint16_t)(*d++ << 8);
        for (int i = 0; i < 8; ++i) crc = (uint16_t)((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
    }
    return crc;
}
MS1_SZ static int load(unsigned sector) {
    if (cached == (int)sector) return 0;
    if (dirty) return -2;                       /* never drop unsaved changes */
    if (fm1_flash_size() < SECTORS * FM1_FLASH_SECTOR_BYTES) return -2;
    if (fm1_flash_read(sector * FM1_FLASH_SECTOR_BYTES, image, sizeof image) != FM1_FLASH_OK) return -2;
    cached = (int)sector;
    return 0;
}
MS1_SZ static int flush(void) {
    if (!dirty) return 0;
    uint32_t base = (uint32_t)cached * FM1_FLASH_SECTOR_BYTES;
    if (fm1_flash_erase(base) != FM1_FLASH_OK) return -2;
    if (fm1_flash_write(base, image, sizeof image) != FM1_FLASH_OK) return -2;   /* image stays dirty: retried on the next poll */
    dirty = 0;
    return 0;
}
MS1_SZ int ms1_store_read(unsigned slot, uint8_t out[MS1_SLOT_BYTES]) {
    if (slot >= MS1_SLOTS) return -1;
    unsigned sector = slot / PER_SECTOR;
    if (dirty && cached != (int)sector && flush()) return -2;
    if (load(sector)) return -2;
    const uint8_t *r = image + (slot % PER_SECTOR) * RECORD;
    uint16_t crc = (uint16_t)((r[254] << 8) | r[255]);
    if (crc != ms1_crc16(r, MS1_SLOT_BYTES)) return -1;
    memcpy(out, r, MS1_SLOT_BYTES);
    return 0;
}
MS1_SZ int ms1_store_write(unsigned slot, const uint8_t in[MS1_SLOT_BYTES]) {
    if (slot >= MS1_SLOTS) return -1;
    unsigned sector = slot / PER_SECTOR;
    if (dirty && cached != (int)sector && flush()) return -2;   /* moving to another sector: write the old one first */
    if (load(sector)) return -2;
    uint8_t *r = image + (slot % PER_SECTOR) * RECORD;
    memcpy(r, in, MS1_SLOT_BYTES);
    uint16_t crc = ms1_crc16(in, MS1_SLOT_BYTES);
    r[254] = (uint8_t)(crc >> 8); r[255] = (uint8_t)crc;
    dirty = 1;
    changed_at = fm1_millis();
    return 0;
}
MS1_SZ int ms1_store_clear(unsigned slot) {
    if (slot >= MS1_SLOTS) return -1;
    unsigned sector = slot / PER_SECTOR;
    if (dirty && cached != (int)sector && flush()) return -2;
    if (load(sector)) return -2;
    memset(image + (slot % PER_SECTOR) * RECORD, 0xFF, RECORD);   /* erased flash: the CRC does not match, so the slot reads as empty */
    dirty = 1; changed_at = fm1_millis();
    return 0;
}
/* ---- global settings: one 256-byte record at the start of the sector after the slots ---- */
static struct ms1_globals g_pending; static uint8_t g_dirty; static uint32_t g_changed_at;
MS1_SZ static int globals_ok(void) { return fm1_flash_size() >= (SECTORS + 1U) * FM1_FLASH_SECTOR_BYTES; }
MS1_SZ int ms1_globals_load(struct ms1_globals *g) {
    g->midiCh = 0; g->tune = 0; g->transpose = 0; g->clock = 0; g->patAuto = 1;
    if (!globals_ok()) return -1;
    uint8_t r[RECORD];
    if (fm1_flash_read(SECTORS * FM1_FLASH_SECTOR_BYTES, r, sizeof r) != FM1_FLASH_OK) return -1;
    if (r[0] != 'M' || r[1] != 'S' || r[2] != '1' || r[3] != 'G' || r[4] != 1) return -1;
    if (((r[254] << 8) | r[255]) != ms1_crc16(r, 254)) return -1;
    if (r[5] > 16 || (int8_t)r[6] < -50 || (int8_t)r[6] > 50 || (int8_t)r[7] < -12 || (int8_t)r[7] > 12) return -1;
    g->midiCh = r[5]; g->tune = (int8_t)r[6]; g->transpose = (int8_t)r[7]; g->clock = r[8] <= 2 ? (int8_t)r[8] : 0; g->patAuto = r[9] != 0;   /* older records have 0xFF in these two */
    return 0;
}
MS1_SZ void ms1_globals_save(const struct ms1_globals *g) { g_pending = *g; g_dirty = 1; g_changed_at = fm1_millis(); }
/* ---- the working pattern: the second 256-byte record of the same sector ---- */
static uint8_t p_pending[MS1_PAT_BYTES], p_dirty, p_hold;
MS1_SZ int ms1_pattern_load(uint8_t out[MS1_PAT_BYTES]) {
    if (!globals_ok()) return -1;
    uint8_t r[RECORD];
    if (fm1_flash_read(SECTORS * FM1_FLASH_SECTOR_BYTES + RECORD, r, sizeof r) != FM1_FLASH_OK) return -1;
    if (r[0] != 'M' || r[1] != 'S' || r[2] != '1' || r[3] != 'P' || r[4] != 1) return -1;
    if (((r[254] << 8) | r[255]) != ms1_crc16(r, 254)) return -1;
    memcpy(out, r + 8, MS1_PAT_BYTES);
    return 0;
}
MS1_SZ void ms1_pattern_save(const uint8_t in[MS1_PAT_BYTES]) { memcpy(p_pending, in, MS1_PAT_BYTES); p_dirty = 1; g_changed_at = fm1_millis(); }
MS1_SZ void ms1_pattern_hold(int hold) { p_hold = (uint8_t)(hold != 0); }
/* Rewrites the sector after the programs: the settings record and the pattern record.  Only called while no program write is pending, so the sector
 * image can be used as scratch.  The record that did not change is read back and written again as it was. */
MS1_SZ static void sector_flush(int force) {
    const uint8_t gd = g_dirty, pd = (uint8_t)(p_dirty && (force || !p_hold));   /* a held pattern stays queued (its stored record is kept as it is) */
    g_dirty = 0; if (pd) p_dirty = 0;
    if (!globals_ok()) return;
    const uint32_t base = SECTORS * FM1_FLASH_SECTOR_BYTES;
    uint8_t *r = image;
    cached = -1;
    if (fm1_flash_read(base, r, 2 * RECORD) != FM1_FLASH_OK) return;
    if (gd) {
        memset(r, 0xFF, RECORD);
        r[0] = 'M'; r[1] = 'S'; r[2] = '1'; r[3] = 'G'; r[4] = 1; r[5] = g_pending.midiCh; r[6] = (uint8_t)g_pending.tune; r[7] = (uint8_t)g_pending.transpose; r[8] = (uint8_t)g_pending.clock; r[9] = g_pending.patAuto;
        const uint16_t crc = ms1_crc16(r, 254); r[254] = (uint8_t)(crc >> 8); r[255] = (uint8_t)crc;
    }
    if (pd) {
        uint8_t *q = r + RECORD;
        memset(q, 0xFF, RECORD);
        q[0] = 'M'; q[1] = 'S'; q[2] = '1'; q[3] = 'P'; q[4] = 1; memcpy(q + 8, p_pending, MS1_PAT_BYTES);
        const uint16_t crc = ms1_crc16(q, 254); q[254] = (uint8_t)(crc >> 8); q[255] = (uint8_t)crc;
    }
    if (fm1_flash_erase(base) != FM1_FLASH_OK) return;
    (void)fm1_flash_write(base, r, 2 * RECORD);
}
MS1_SZ int ms1_store_poll(uint32_t now, int force) {
    if ((g_dirty || (p_dirty && (force || !p_hold))) && !dirty && (force || (uint32_t)(now - g_changed_at) >= 800U)) sector_flush(force);   /* after any pending program write */
    if (!dirty) return 0;
    if (force || (uint32_t)(now - changed_at) >= 400U) flush();
    return dirty;
}
