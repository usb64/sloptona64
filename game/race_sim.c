/* The per-tick simulation (upstream's nm_race_scene_step: every car's movement, the traffic order, collisions, effects)
 * in a file of its own, built twice (the Makefile: race_sim_o3 and race_sim_os; -O2 was dropped: only 10% smaller
 * than -O3, and the heap needs the room). -O3 inlines everything: a car's step is more code than the VR4300's 16 KiB instruction cache, so it
 * may be fetched again from RDRAM for each of the 40 cars. The benchmark's race stage times each build (plan row 54);
 * race.c picks one at run time (race_set_sim_build). */
#include "race_scene.h"
#include "race_sim.h"

int RACE_SIM_NAME(nm_race_scene_t *s, const nm_drive_params_t *math, const nm_intro_speed_params_t *speed,
                  const nm_contact_pack_t *contact, const nm_road_pack_t *road, const nm_path_pack_t paths[8],
                  const nm_player_tick_input_t *input, unsigned collision_phase, nm_road_marks_t *marks,
                  unsigned mark_capacity, const nm_crash_row_t *rows, unsigned row_count) {
    return nm_race_scene_step(s, math, speed, contact, road, paths, input, 0, 0, 0, collision_phase, marks,
                              mark_capacity, rows, row_count);
}
