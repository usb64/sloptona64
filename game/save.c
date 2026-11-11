/* The best-time records on the cartridge's EEPROM: game/save.h.
 *
 * Layout (16 kbit EEPROM, 2048 bytes): "DAY1", a checksum of what follows (u32), then the three courses' 24
 * records (upstream's nm_race_record_t, as the CPU holds them), 1736 bytes in all. A blank or foreign EEPROM,
 * or none (an emulator or cart without it): the arcade's defaults stay. */
#include <libdragon.h>
#include <string.h>
#include "save.h"
#include "race.h"

#define SAVE_MAGIC 0x44415931u   /* "DAY1" */
enum { RECORDS_BYTES = 3 * 24 * sizeof(nm_race_record_t), SAVE_BYTES = 8 + RECORDS_BYTES };
_Static_assert(SAVE_BYTES <= 2048, "the records fit a 16 kbit EEPROM");

static uint32_t checksum(const uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 16777619u;
    return h;
}

static int present(void) {
    static int type = -1;
    if (type < 0) type = eeprom_present();
    return type == EEPROM_16K;
}

int save_load(void) {
    if (!present()) { debugf("SAVE no 16 kbit EEPROM: the arcade's records\n"); return 0; }
    static uint8_t buf[SAVE_BYTES];
    eeprom_read_bytes(buf, 0, SAVE_BYTES);
    uint32_t magic, sum;
    memcpy(&magic, buf, 4); memcpy(&sum, buf + 4, 4);
    if (magic != SAVE_MAGIC || sum != checksum(buf + 8, RECORDS_BYTES)) {
        debugf("SAVE EEPROM blank or not ours: the arcade's records\n");
        return 0;
    }
    for (unsigned c = 0; c < 3; ++c)
        memcpy(race_records(c), buf + 8 + c * 24 * sizeof(nm_race_record_t), 24 * sizeof(nm_race_record_t));
    debugf("SAVE records read\n");
    return 1;
}

void save_write(void) {
    if (!present()) return;
    static uint8_t buf[SAVE_BYTES];
    for (unsigned c = 0; c < 3; ++c)
        memcpy(buf + 8 + c * 24 * sizeof(nm_race_record_t), race_records(c), 24 * sizeof(nm_race_record_t));
    const uint32_t magic = SAVE_MAGIC, sum = checksum(buf + 8, RECORDS_BYTES);
    memcpy(buf, &magic, 4); memcpy(buf + 4, &sum, 4);
    eeprom_write_bytes(buf, 0, SAVE_BYTES);
    /* Read back: a cartridge whose EEPROM did not take the write says so in the log. */
    static uint8_t check[SAVE_BYTES];
    eeprom_read_bytes(check, 0, SAVE_BYTES);
    debugf("SAVE records written (%s)\n", memcmp(buf, check, SAVE_BYTES) ? "read back DIFFERENT" : "read back equal");
}
