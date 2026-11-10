/* The structs upstream's gameplay packs hold, for tools/native/convert_packs.py:
 * compiled for the N64's ABI with debug information, never linked. One object
 * of each type keeps its DWARF description in the object file. */
#include "drive.h"
#include "contact.h"
#include "road.h"
#include "path.h"
#include "visibility.h"

nm_drive_params_t pack_type_drive;
nm_contact_quad_t pack_type_contact_quad;
nm_road_profile_t pack_type_road_profile;
nm_road_map_t pack_type_road_map;
nm_road_awards_t pack_type_road_awards;
nm_road_grid_t pack_type_road_grid;
nm_road_start_t pack_type_road_start;
nm_path_row_t pack_type_path_row;
nm_scenery_probe_t pack_type_scenery_probe;
nm_scenery_cell_t pack_type_scenery_cell;
nm_scenery_range_t pack_type_scenery_range;
