/* What game/save.c takes from libdragon, for tools/save_test.c. */
#include <stddef.h>
#include <stdint.h>
#include <string.h>
enum { EEPROM_NONE, EEPROM_4K, EEPROM_16K };
#define debugf(...) ((void)0)
int eeprom_present(void);
int eeprom_is_busy(void);
void eeprom_read_bytes(void *to, size_t at, size_t n);
void eeprom_write_bytes(const void *from, size_t at, size_t n);
