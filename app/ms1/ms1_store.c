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
    g->midiCh = 0; g->tune = 0; g->transpose = 0; g->clock = 0; g->patAuto = 1; g->songLoop = 1; g->theme = 0;
    if (!globals_ok()) return -1;
    uint8_t r[RECORD];
    if (fm1_flash_read(SECTORS * FM1_FLASH_SECTOR_BYTES, r, sizeof r) != FM1_FLASH_OK) return -1;
    if (r[0] != 'M' || r[1] != 'S' || r[2] != '1' || r[3] != 'G' || r[4] != 1) return -1;
    if (((r[254] << 8) | r[255]) != ms1_crc16(r, 254)) return -1;
    if (r[5] > 16 || (int8_t)r[6] < -50 || (int8_t)r[6] > 50 || (int8_t)r[7] < -12 || (int8_t)r[7] > 12) return -1;
    g->midiCh = r[5]; g->tune = (int8_t)r[6]; g->transpose = (int8_t)r[7]; g->clock = r[8] <= 2 ? (int8_t)r[8] : 0; g->patAuto = r[9] != 0; g->songLoop = r[10] != 0; g->theme = r[11] < 6 ? r[11] : 0;   /* older records have 0xFF in these: auto-save on, song loops */
    return 0;
}
MS1_SZ void ms1_globals_save(const struct ms1_globals *g) { g_pending = *g; g_dirty = 1; g_changed_at = fm1_millis(); }
/* ---- the pattern slots and the song: records after the settings, 256 bytes each, 16 to a sector.  Record 0 = settings, 1..8 = slots 1-8, 9 = the song, 10.. = slots 9-32 ---- */
static uint8_t p_pending[MS1_PAT_SLOTS][MS1_PAT_BYTES], p_hold; static uint32_t p_dirty;   /* p_dirty: bit per slot that is queued */
static struct ms1_song s_pending; static uint8_t s_dirty;
enum { SONG_STORED = 64, SONG_REC = 9, STORE_RECS = 2 + MS1_PAT_SLOTS, STORE_SECS = (STORE_RECS + 15) / 16 };
MS1_SZ static unsigned slot_rec(unsigned slot) { return slot < 8 ? 1 + slot : 2 + slot; }
MS1_SZ static int rec_ok(unsigned rec) { return fm1_flash_size() >= (SECTORS + rec / 16 + 1U) * FM1_FLASH_SECTOR_BYTES; }
MS1_SZ static int rec_read(unsigned rec, uint8_t tag, uint8_t r[RECORD]) {
    if (!rec_ok(rec)) return -1;
    if (fm1_flash_read(SECTORS * FM1_FLASH_SECTOR_BYTES + rec * RECORD, r, RECORD) != FM1_FLASH_OK) return -1;
    if (r[0] != 'M' || r[1] != 'S' || r[2] != '1' || r[3] != tag || r[4] != 1) return -1;
    return ((r[254] << 8) | r[255]) == ms1_crc16(r, 254) ? 0 : -1;
}
MS1_SZ int ms1_pattern_load(unsigned slot, uint8_t out[MS1_PAT_BYTES]) {
    if (slot >= MS1_PAT_SLOTS) return -1;
    if ((p_dirty >> slot) & 1U) { memcpy(out, p_pending[slot], MS1_PAT_BYTES); return 0; }   /* queued, not written yet */
    uint8_t r[RECORD];
    if (rec_read(slot_rec(slot), 'P', r) != 0) return -1;
    memcpy(out, r + 8, MS1_PAT_BYTES);
    return 0;
}
MS1_SZ void ms1_pattern_save(unsigned slot, const uint8_t in[MS1_PAT_BYTES]) { if (slot >= MS1_PAT_SLOTS) return; memcpy(p_pending[slot], in, MS1_PAT_BYTES); p_dirty |= 1UL << slot; g_changed_at = fm1_millis(); }
MS1_SZ void ms1_pattern_hold(int hold) { p_hold = (uint8_t)(hold != 0); }
MS1_SZ int ms1_song_load(struct ms1_song *s) {
    if (s_dirty) { *s = s_pending; return 0; }
    uint8_t r[RECORD];
    if (rec_read(SONG_REC, 'S', r) != 0) return -1;
    const uint8_t *b = r + 8;   /* the stored record: len, on, slot[64], reps[64], cur (as when songs had 64 entries); a longer song is cut to the first MS1_SONG_MAX entries */
    if (b[0] < 1 || b[0] > SONG_STORED || b[2 + SONG_STORED * 2] >= MS1_PAT_SLOTS) return -1;
    s->len = b[0] > MS1_SONG_MAX ? MS1_SONG_MAX : b[0]; s->on = b[1]; s->cur = b[2 + SONG_STORED * 2];
    for (unsigned i = 0; i < MS1_SONG_MAX; i++) { s->slot[i] = b[2 + i]; s->reps[i] = b[2 + SONG_STORED + i]; if (s->slot[i] >= MS1_PAT_SLOTS || s->reps[i] < 1 || s->reps[i] > 16) return -1; }
    return 0;
}
MS1_SZ void ms1_song_save(const struct ms1_song *s) { s_pending = *s; s_dirty = 1; g_changed_at = fm1_millis(); }
/* Rewrites the sectors after the programs that hold changed records: the settings, the pattern slots and the song.  Only called while no program write is pending, so the sector
 * image can be used as scratch.  The records that did not change are read back and written again as they were; a sector without a change is not touched. */
MS1_SZ static void put_rec(uint8_t *q, uint8_t tag, const void *data, unsigned n) {
    memset(q, 0xFF, RECORD);
    q[0] = 'M'; q[1] = 'S'; q[2] = '1'; q[3] = tag; q[4] = 1; memcpy(q + 8, data, n);
    const uint16_t crc = ms1_crc16(q, 254); q[254] = (uint8_t)(crc >> 8); q[255] = (uint8_t)crc;
}
MS1_SZ static void sector_flush(int force) {
    const uint8_t gd = g_dirty, sd = (uint8_t)(s_dirty && (force || !p_hold));   /* held patterns and song stay queued (their stored records are kept as they are) */
    const uint32_t pd = force || !p_hold ? p_dirty : 0;
    g_dirty = 0; p_dirty &= ~pd; if (sd) s_dirty = 0;
    cached = -1;
    for (unsigned sec = 0; sec < STORE_SECS; sec++) {
        uint8_t *r = image; unsigned any = 0;
        const uint32_t base = (SECTORS + sec) * FM1_FLASH_SECTOR_BYTES;
        if (!rec_ok(sec * 16U) || fm1_flash_read(base, r, FM1_FLASH_SECTOR_BYTES) != FM1_FLASH_OK) continue;
        if (sec == 0 && gd) {
            memset(r, 0xFF, RECORD);
            r[0] = 'M'; r[1] = 'S'; r[2] = '1'; r[3] = 'G'; r[4] = 1; r[5] = g_pending.midiCh; r[6] = (uint8_t)g_pending.tune; r[7] = (uint8_t)g_pending.transpose; r[8] = (uint8_t)g_pending.clock; r[9] = g_pending.patAuto; r[10] = g_pending.songLoop; r[11] = g_pending.theme;
            const uint16_t crc = ms1_crc16(r, 254); r[254] = (uint8_t)(crc >> 8); r[255] = (uint8_t)crc; any = 1;
        }
        if (sd && SONG_REC / 16U == sec) { { uint8_t b[2 + SONG_STORED * 2 + 1]; memset(b, 0, sizeof b); memset(b + 2 + SONG_STORED, 1, SONG_STORED); b[0] = s_pending.len; b[1] = s_pending.on; b[2 + SONG_STORED * 2] = s_pending.cur; for (unsigned i = 0; i < MS1_SONG_MAX; i++) { b[2 + i] = s_pending.slot[i]; b[2 + SONG_STORED + i] = s_pending.reps[i]; } put_rec(r + (SONG_REC % 16U) * RECORD, 'S', b, sizeof b); } any = 1; }
        for (unsigned i = 0; i < MS1_PAT_SLOTS; i++) if (((pd >> i) & 1U) && slot_rec(i) / 16U == sec) { put_rec(r + (slot_rec(i) % 16U) * RECORD, 'P', p_pending[i], MS1_PAT_BYTES); any = 1; }
        if (!any) continue;
        if (fm1_flash_erase(base) != FM1_FLASH_OK) continue;
        (void)fm1_flash_write(base, r, FM1_FLASH_SECTOR_BYTES);
    }
}
/* ---- DWGS user waves: records 64 x 256 bytes, 16 to a sector, in the four sectors after the pattern sectors (they share the program sector cache) ---- */
enum { WAVE_SEC0 = SECTORS + STORE_SECS, WAVE_SECS = MS1_WAVES / PER_SECTOR };
MS1_SZ int ms1_wave_capacity(void) {
    const uint32_t have = fm1_flash_size() / FM1_FLASH_SECTOR_BYTES;
    if (have <= WAVE_SEC0) return 0;
    const uint32_t sec = have - WAVE_SEC0 > WAVE_SECS ? WAVE_SECS : have - WAVE_SEC0;
    return (int)(sec * PER_SECTOR);
}
MS1_SZ int ms1_wave_read(unsigned n, uint8_t out[MS1_WAVE_PAYLOAD]) {
    if (n >= MS1_WAVES || (int)n >= ms1_wave_capacity()) return -1;
    const unsigned sector = WAVE_SEC0 + n / PER_SECTOR, off = (n % PER_SECTOR) * RECORD;
    uint8_t tmp[RECORD]; const uint8_t *r = tmp;
    if (cached == (int)sector) r = image + off;   /* a queued write is in the sector cache */
    else if (fm1_flash_read(sector * FM1_FLASH_SECTOR_BYTES + off, tmp, sizeof tmp) != FM1_FLASH_OK) return -1;
    if (r[0] != 'M' || r[1] != 'S' || r[2] != '1' || r[3] != 'W' || r[4] != 1 || r[5] != n) return -1;
    if (((r[254] << 8) | r[255]) != ms1_crc16(r, 254)) return -1;
    if (r[9] < 1 || r[9] > MS1_WAVE_MAXH) return -1;
    memcpy(out, r + 8, MS1_WAVE_PAYLOAD);
    return 0;
}
MS1_SZ int ms1_wave_write(unsigned n, const uint8_t in[MS1_WAVE_PAYLOAD]) {
    if (n >= MS1_WAVES || (int)n >= ms1_wave_capacity() || in[1] < 1 || in[1] > MS1_WAVE_MAXH) return -1;
    const unsigned sector = WAVE_SEC0 + n / PER_SECTOR;
    if (dirty && cached != (int)sector && flush()) return -2;
    if (load(sector)) return -2;
    uint8_t *r = image + (n % PER_SECTOR) * RECORD;
    memset(r, 0xFF, RECORD);
    r[0] = 'M'; r[1] = 'S'; r[2] = '1'; r[3] = 'W'; r[4] = 1; r[5] = (uint8_t)n; r[6] = 0; r[7] = 0;
    memcpy(r + 8, in, MS1_WAVE_PAYLOAD);
    const uint16_t crc = ms1_crc16(r, 254); r[254] = (uint8_t)(crc >> 8); r[255] = (uint8_t)crc;
    dirty = 1; changed_at = fm1_millis();
    return 0;
}
MS1_SZ int ms1_wave_clear(unsigned n) {
    if (n >= MS1_WAVES || (int)n >= ms1_wave_capacity()) return -1;
    const unsigned sector = WAVE_SEC0 + n / PER_SECTOR;
    if (dirty && cached != (int)sector && flush()) return -2;
    if (load(sector)) return -2;
    memset(image + (n % PER_SECTOR) * RECORD, 0xFF, RECORD);
    dirty = 1; changed_at = fm1_millis();
    return 0;
}
MS1_SZ unsigned ms1_wave_count(void) {
    uint8_t p[MS1_WAVE_PAYLOAD]; unsigned c = 0;
    for (unsigned n = 0; n < MS1_WAVES; n++) if (ms1_wave_read(n, p) == 0) c++;
    return c;
}
MS1_SZ int ms1_store_poll(uint32_t now, int force) {
    if ((g_dirty || ((p_dirty || s_dirty) && (force || !p_hold))) && !dirty && (force || (uint32_t)(now - g_changed_at) >= 800U)) sector_flush(force);   /* after any pending program write */
    if (!dirty) return 0;
    if (force || (uint32_t)(now - changed_at) >= 400U) flush();
    return dirty;
}
