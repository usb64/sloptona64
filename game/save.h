#ifndef SLOPTONA64_SAVE_H
#define SLOPTONA64_SAVE_H
/* The best-time records on the cartridge's EEPROM (16 kbit; game/save.c). */
/* At boot: the records saved, if any, in place of the arcade's defaults. 1 when some were read. */
int save_load(void);
/* After a race that took a place in a table. */
void save_write(void);
#endif
