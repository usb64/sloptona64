/* The cartridge's save, a 16 kbit EEPROM (2048 bytes): game/save.h.
 *
 * Blocks for the settings, the controls, the picture's place and the three courses' records and time trials, each kept twice. A save goes over the older copy only, with
 * a number one higher and a checksum of the whole: power lost while it is written leaves the other copy as it was, and
 * the newest copy whose checksum holds is read. None that holds (a new cartridge, another game's save): the defaults.
 * Nothing else of the cartridge is written, ever: the EEPROM is a chip of its own, and the game starts whatever is in it.
 *
 *   0     records, two copies of 520 bytes: header, 3 x 24 records of 7 bytes, checksum
 *   1040  settings, two copies of 32 bytes
 *   1104  controls, two copies of 32 bytes
 *   1168  the picture's place on the screen, two copies of 32 bytes
 *   1232  time trials, two copies of 352 bytes: header, 3 x 16 records of 7 bytes, checksum (to 1936)
 *
 * (Before 23 December: "DAY1", a checksum and the records as the CPU holds them at 0, "SET" and a byte of settings at
 * 2044, the engine's volume at 2043. Read once, then saved as above.) */
#include <libdragon.h>
#include <string.h>
#include "save.h"
#include "race.h"
#include "sound.h"

typedef struct { uint32_t magic; uint16_t number, size; } head_t;   /* size: the data's bytes */
typedef struct { uint32_t magic; uint16_t at, room; uint16_t number; int8_t newest; } block_t;   /* newest: -1 none */
enum { RECORDS = 3 * 24, TRIALS = 3 * RACE_TRIALS, RECORD_BYTES = 7 };
static block_t blocks[SAVE_BLOCKS] = {
    [SAVE_RECORDS] = { 0x534c5231u /* "SLR1" */, 0, 520, 0, -1 },
    [SAVE_SETTINGS] = { 0x534c5331u /* "SLS1" */, 1040, 32, 0, -1 },
    [SAVE_CONTROLS] = { 0x534c4331u /* "SLC1" */, 1104, 32, 0, -1 },
    [SAVE_SCREEN] = { 0x534c5a31u /* "SLZ1" */, 1168, 32, 0, -1 },
    [SAVE_TRIALS] = { 0x534c5431u /* "SLT1" */, 1232, 352, 0, -1 },
};
_Static_assert(sizeof(head_t) + RECORDS * RECORD_BYTES + 4 <= 520, "the records fit their copy");
_Static_assert(sizeof(head_t) + TRIALS * RECORD_BYTES + 4 <= 352, "the trials fit theirs");

static uint32_t checksum(const uint8_t *p, size_t n) {   /* CRC-32: every torn or flipped run of up to 32 bits shows */
    uint32_t h = ~0u;
    for (size_t i = 0; i < n; ++i) {
        h ^= p[i];
        for (unsigned k = 0; k < 8; ++k) h = h >> 1 ^ (h & 1 ? 0xedb88320u : 0);
    }
    return ~h;
}

int save_present(void) {
    static int type = -1;
    if (type < 0) type = eeprom_present();
    return type == EEPROM_16K;
}

int save_read(unsigned which, void *data, unsigned size) {
    block_t *b = &blocks[which];
    b->newest = -1;
    if (!save_present()) return 0;
    for (int copy = 0; copy < 2; ++copy) {
        uint8_t buf[520];
        head_t head;
        eeprom_read_bytes(buf, b->at + (size_t)copy * b->room, b->room);
        memcpy(&head, buf, sizeof head);
        if (head.magic != b->magic || head.size != size || sizeof head + size + 4 > b->room) continue;
        uint32_t sum;
        memcpy(&sum, buf + sizeof head + size, 4);
        if (sum != checksum(buf, sizeof head + size)) { debugf("SAVE block %u copy %d damaged: left\n", which, copy); continue; }
        if (b->newest >= 0 && (int16_t)(head.number - b->number) <= 0) continue;
        b->newest = (int8_t)copy;
        b->number = head.number;
        memcpy(data, buf + sizeof head, size);
    }
    debugf("SAVE block %u: %s %d, number %u\n", which, b->newest < 0 ? "none" : "copy", b->newest, b->number);
    return b->newest >= 0;
}

void save_put(unsigned which, const void *data, unsigned size) {
    block_t *b = &blocks[which];
    if (!save_present() || sizeof(head_t) + size + 4 > b->room) return;
    /* libdragon writes in the background, the 8-byte blocks in any order (15 ms each): only one copy may be under way. */
    while (eeprom_is_busy()) sound_top_up();
    uint8_t buf[520];
    const head_t head = { b->magic, (uint16_t)(b->number + 1), (uint16_t)size };
    memcpy(buf, &head, sizeof head);
    memcpy(buf + sizeof head, data, size);
    const uint32_t sum = checksum(buf, sizeof head + size);
    memcpy(buf + sizeof head + size, &sum, 4);
    const int copy = b->newest == 0;
    eeprom_write_bytes(buf, b->at + (size_t)copy * b->room, sizeof head + size + 4);
    b->newest = (int8_t)copy;
    b->number = head.number;
    debugf("SAVE block %u written: copy %d, number %u\n", which, copy, b->number);
}

/* A record's words that the defaults do not give: its time (24 bits), view (2), flags (6) and name (24). Its rank is its
 * place's, its second time the first's. */
static void pack(uint8_t *p, const nm_race_record_t *r) {
    p[0] = (uint8_t)(r->time >> 16); p[1] = (uint8_t)(r->time >> 8); p[2] = (uint8_t)r->time;
    p[3] = (uint8_t)((r->view & 3) | (r->flags & 63) << 2);
    p[4] = (uint8_t)(r->name >> 16); p[5] = (uint8_t)(r->name >> 8); p[6] = (uint8_t)r->name;
}
static void unpack(nm_race_record_t *r, const uint8_t *p) {
    r->time = r->time_copy = (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
    r->view = p[3] & 3; r->flags = p[3] >> 2;
    r->name = (uint32_t)p[4] << 16 | (uint32_t)p[5] << 8 | p[6];
}

static int old_records(void) {
    enum { BYTES = RECORDS * sizeof(nm_race_record_t) };
    static uint8_t buf[8 + BYTES];
    uint32_t magic, sum, h = 2166136261u;
    eeprom_read_bytes(buf, 0, sizeof buf);
    memcpy(&magic, buf, 4); memcpy(&sum, buf + 4, 4);
    for (size_t i = 8; i < sizeof buf; ++i) h = (h ^ buf[i]) * 16777619u;
    if (magic != 0x44415931u || sum != h) return 0;
    for (unsigned c = 0; c < 3; ++c) memcpy(race_records(c), buf + 8 + c * (BYTES / 3), BYTES / 3);
    return 1;
}

void save_load(void) {
    if (!save_present()) { debugf("SAVE no 16 kbit EEPROM: nothing is kept\n"); return; }
    uint8_t packed[RECORDS * RECORD_BYTES];
    if (save_read(SAVE_RECORDS, packed, sizeof packed)) {
        for (unsigned i = 0; i < RECORDS; ++i) unpack(race_records(i / 24) + i % 24, packed + i * RECORD_BYTES);
    } else if (old_records()) {
        debugf("SAVE records of the old layout\n");
        save_write(0);
    }
    if (save_read(SAVE_TRIALS, packed, TRIALS * RECORD_BYTES))
        for (unsigned i = 0; i < TRIALS; ++i) unpack(race_trials(i / RACE_TRIALS) + i % RACE_TRIALS, packed + i * RECORD_BYTES);
}

void save_write(int trials) {
    uint8_t packed[RECORDS * RECORD_BYTES];
    const unsigned places = trials ? RACE_TRIALS : 24;
    for (unsigned i = 0; i < 3 * places; ++i)
        pack(packed + i * RECORD_BYTES, (trials ? race_trials(i / places) : race_records(i / places)) + i % places);
    save_put(trials ? SAVE_TRIALS : SAVE_RECORDS, packed, 3 * places * RECORD_BYTES);
}
