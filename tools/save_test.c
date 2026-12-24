/* The cartridge's save (game/save.c) on a PC, the power cut at every point of every save.
 *
 *   mkdir -p build/save_test && printf '#include "../../tools/save_test.h"\n' > build/save_test/libdragon.h
 *   gcc -O2 -Ibuild/save_test -Igame -Isrc/render -Iextern/daytona-arcade-recomp/platform/dreamcast-native/include \
 *       tools/save_test.c game/save.c -o build/save_test/run -lm && build/save_test/run
 *
 * The chip takes blocks of 8 bytes in any order (libdragon's writer), and the block under way when the power goes may
 * hold anything. After each cut the next boot must read a whole save: the last one finished or the one being made. */
#include <stdio.h>
#include <stdlib.h>
#include "save_test.h"
#include "save.h"
#include "race_scene.h"

static uint8_t chip[2048];
static int cut = -1;            /* blocks still written before the power goes; -1: it stays */
static nm_race_record_t records[3][24];
nm_race_record_t *race_records(unsigned course) { return records[course]; }
void sound_top_up(void) {}
int eeprom_present(void) { return EEPROM_16K; }
int eeprom_is_busy(void) { return 0; }
void eeprom_read_bytes(void *to, size_t at, size_t n) { memcpy(to, chip + at, n); }
void eeprom_write_bytes(const void *from, size_t at, size_t n) {
    uint8_t want[2048];
    memcpy(want, chip, sizeof want);
    memcpy(want + at, from, n);
    unsigned order[256], count = 0;
    for (unsigned b = at / 8; b <= (at + n - 1) / 8; ++b) order[count++] = b;
    for (unsigned i = count; i > 1; --i) { const unsigned j = rand() % i, t = order[i - 1]; order[i - 1] = order[j]; order[j] = t; }
    for (unsigned i = 0; i < count; ++i) {
        if (cut == 0) { for (unsigned k = 0; k < 8; ++k) chip[order[i] * 8 + k] = (uint8_t)rand(); return; }
        memcpy(chip + order[i] * 8, want + order[i] * 8, 8);
        if (cut > 0) --cut;
    }
}
static void fill(unsigned v) {
    for (unsigned c = 0; c < 3; ++c) for (unsigned i = 0; i < 24; ++i) {
        nm_race_record_t *r = &records[c][i];
        r->time = r->time_copy = (v * 7919 + c * 100 + i) & 0xffffff; r->view = v & 3; r->flags = i & 63; r->name = (v * 31 + i) & 0xffffff;
    }
}
static int holds(unsigned v) {
    nm_race_record_t now[3][24], want[3][24];
    memcpy(now, records, sizeof now);
    memset(records, 0, sizeof records);
    fill(v);
    memcpy(want, records, sizeof want);
    memcpy(records, now, sizeof now);
    for (unsigned i = 0; i < 72; ++i) {
        const nm_race_record_t *a = &now[0][0] + i, *b = &want[0][0] + i;
        if (a->time != b->time || a->time_copy != b->time_copy || a->view != b->view || a->flags != b->flags || a->name != b->name) return 0;
    }
    return 1;
}
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); return 1; } } while (0)

int main(void) {
    unsigned cuts = 0;
    uint8_t s[16], got[16], c[16];
    for (unsigned round = 0; round < 40; ++round) {
        memset(chip, round & 1 ? 0xff : 0, sizeof chip);   /* a new chip */
        CHECK(!save_read(SAVE_SETTINGS, got, sizeof got));
        fill(999); save_load(); CHECK(holds(999));         /* nothing saved: the defaults stay */
        fill(1); save_write();
        memset(s, 1, sizeof s); save_put(SAVE_SETTINGS, s, sizeof s);
        CHECK(!save_read(SAVE_CONTROLS, got, sizeof got));   /* the settings' block is not taken for it */
        memset(c, 1, sizeof c); save_put(SAVE_CONTROLS, c, sizeof c);
        unsigned last = 1, last_s = 1, last_c = 1;
        for (unsigned v = 2; v < 80; ++v) {
            fill(v); cut = (int)((v + round) % 70); save_write();
            const int whole = cut != 0; cut = -1;
            memset(records, 0, sizeof records); save_load();
            CHECK(holds(v) || holds(last));
            if (whole && (v + round) % 70 >= 65) CHECK(holds(v));
            last = holds(v) ? v : last;
            memset(s, (int)v, sizeof s); cut = (int)(v % 6); save_put(SAVE_SETTINGS, s, sizeof s); cut = -1;
            CHECK(save_read(SAVE_SETTINGS, got, sizeof got));
            CHECK(got[0] == got[15] && (got[0] == v || got[0] == last_s));
            last_s = got[0];
            memset(c, (int)v, sizeof c); cut = (int)(v % 5); save_put(SAVE_CONTROLS, c, sizeof c); cut = -1;
            CHECK(save_read(SAVE_CONTROLS, got, sizeof got));
            CHECK(got[0] == got[15] && (got[0] == v || got[0] == last_c));
            last_c = got[0];
            CHECK(save_read(SAVE_SETTINGS, got, sizeof got) && got[0] == last_s);   /* each block leaves the others alone */
            cuts += 3;
        }
        /* One copy of each spoilt: the other is read. Both: the defaults, and saving works again. */
        fill(200); save_write(); fill(201); save_write();
        chip[100] ^= 4; save_load(); CHECK(holds(200) || holds(201));
        chip[620] ^= 4; fill(999); save_load(); CHECK(holds(999));
        fill(5); save_write(); memset(records, 0, sizeof records); save_load(); CHECK(holds(5));
    }
    /* The number runs over 65535. */
    for (unsigned v = 0; v < 70000; ++v) { memset(s, (int)(v & 255), sizeof s); save_put(SAVE_SETTINGS, s, sizeof s); }
    CHECK(save_read(SAVE_SETTINGS, got, sizeof got) && got[3] == (69999 & 255));
    /* The layout before 23 December. */
    {
        enum { OLD = 3 * 24 * sizeof(nm_race_record_t) };
        fill(77);
        uint32_t h = 2166136261u, magic = 0x44415931u;
        const uint8_t *p = (const uint8_t *)records;
        for (size_t i = 0; i < OLD; ++i) h = (h ^ p[i]) * 16777619u;
        memcpy(chip, &magic, 4); memcpy(chip + 4, &h, 4); memcpy(chip + 8, records, OLD);
        memset(records, 0, sizeof records); save_load(); CHECK(holds(77));
        memset(records, 0, sizeof records); save_load(); CHECK(holds(77));   /* now from the new layout */
    }
    printf("save test: PASS (%u saves cut short)\n", cuts);
    return 0;
}
