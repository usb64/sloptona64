#ifndef SLOPTONA64_SELECT_SCREEN_H
#define SLOPTONA64_SELECT_SCREEN_H
/* The arcade's course select, transmission select and GENTLEMEN START YOUR ENGINES screens
 * (game/select_screen.c): upstream's select logic (include/select.h) on the arcade's art
 * (tools/scene/convert_select.py). */
/* Runs the screens to their end: 1 with the course (0 Beginner, 1 Expert, 2 Advanced, as the race takes it) and
 * the transmission (0 automatic, 1 manual; [1]: the second driver's, multiplayer only); *pounding: 1 if a C button was pressed from the transmission screen on (the race's
 * music then Pounding Pavement), else left as it is; 0 when the art is missing. */
int select_run(unsigned *course, unsigned transmission[2], int *pounding);
/* Nonzero: the choices made without a pad (the flow test: that course, from 1, and manual). */
extern int select_autopilot;
/* 0..65535: the transmission screen's cars drawn at this spin (comparisons with the arcade's pictures). */
extern int select_spin_override;
#endif
