/* The per-tick simulation (upstream's nm_race_scene_step: every car's movement, the traffic order, collisions, effects)
 * in a file of its own, built -O3 (the Makefile). -Os, smaller against the VR4300's 16 KiB instruction cache, was 12%
 * slower on the console (plan row 54: 7.43 against 6.63 ms a tick), and -O2 about as large as -O3. */
#include "race_scene.h"
#include "race_sim.h"

int RACE_SIM_NAME(nm_race_scene_t *s, const nm_drive_params_t *math, const nm_intro_speed_params_t *speed,
                  const nm_contact_pack_t *contact, const nm_road_pack_t *road, const nm_path_pack_t paths[8],
                  const nm_player_tick_input_t *input, unsigned collision_phase, nm_road_marks_t *marks,
                  unsigned mark_capacity, const nm_crash_row_t *rows, unsigned row_count) {
    return nm_race_scene_step(s, math, speed, contact, road, paths, input, 0, 0, 0, collision_phase, marks,
                              mark_capacity, rows, row_count);
}
