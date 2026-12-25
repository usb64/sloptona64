#!/bin/sh
# fuzz_race.sh [FIRST_SEED [RACES]]: builds and runs fuzz_race.c (its head says what it is).
set -e
cd "$(dirname "$0")/../.."
D=extern/daytona-arcade-recomp/platform/dreamcast-native N=build/romdata/native O=build/fuzz_race
I="-Itools/native/host -Igame -Isrc/render -Isrc/platform -I$D/include -I$D/code -Ibuild/game/gen"
for i in intro podium-data race-start-data record-data intent-data result-data name; do I="$I -I$N/headers/$i"; done
F="-DNM_FAR_OPPONENT_PERIOD=4 -DNM_FAR_OPPONENT_BEHIND=5 -DNM_OPPONENT_TIERS_EXTERN -DNM_RACE_SOLO_EXTERN -DNM_RACE_PACE_EXTERN -DNM_RACE_DUO_EXTERN -DNM_RACE_UNSEEN_EXTERN -DNM_NATIVE_MATH -DGAME_COUNTRY=0"
${CC:-gcc} -O1 -g -w $I $F ${SANITIZE--fsanitize=address,undefined -fno-sanitize-recover=undefined} -DRACE_SIM_NAME=race_sim_o3 tools/native/fuzz_race.c game/race_sim.c \
    $D/code/drive.c $D/code/contact.c $D/code/road.c $D/code/path.c $D/code/visibility.c $D/code/meshpack.c $D/code/render/scene/damage_bodies.c $D/code/props.c $D/code/props_scene.c $D/code/expert_actors.c -o $O -lm
UBSAN_OPTIONS=print_stacktrace=1 $O "$@"
