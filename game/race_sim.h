/* The per-tick simulation built at three optimisation levels (race_sim.c; plan row 54). */
#ifndef RACE_SIM_H
#define RACE_SIM_H
#include "race_scene.h"
typedef int race_sim_fn(nm_race_scene_t *s, const nm_drive_params_t *math, const nm_intro_speed_params_t *speed,
                        const nm_contact_pack_t *contact, const nm_road_pack_t *road, const nm_path_pack_t paths[8],
                        const nm_player_tick_input_t *input, unsigned collision_phase, nm_road_marks_t *marks,
                        unsigned mark_capacity, const nm_crash_row_t *rows, unsigned row_count);
race_sim_fn race_sim_o3, race_sim_o2, race_sim_os;
#endif
