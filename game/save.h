#ifndef SLOPTONA64_SAVE_H
#define SLOPTONA64_SAVE_H
/* The cartridge's save (a 16 kbit EEPROM; game/save.c): the best-time records, the settings and the controls, each in two copies
 * written in turn, so that power lost during a save costs that save alone. */
enum { SAVE_RECORDS, SAVE_SETTINGS, SAVE_CONTROLS, SAVE_SCREEN, SAVE_TRIALS, SAVE_BLOCKS };
int save_present(void);
/* The newest whole copy of a block of `size` bytes: 0 when there is none. */
int save_read(unsigned which, void *data, unsigned size);
/* The block written over its older copy, in the background; waits for the save before it, the sound kept fed. */
void save_put(unsigned which, const void *data, unsigned size);

/* At boot, after the settings: the records saved, if any, in place of the arcade's defaults. */
void save_load(void);
/* After a race that took a place in a table (trials: a time trial's), or race_records_reset. */
void save_write(int trials);
#endif
