#!/bin/sh
# The gameplay's data from your ROM set, by upstream's tools (its asset recipe's steps rom_packs and rom_headers).
#
#   build_native.sh packs   IMAGES EXPORT OUT     OUT/*.dnd .dnc .dnr .dnp .dnv
#   build_native.sh headers IMAGES OUT            OUT/*/*.h
#
# IMAGES: upstream's build/rom_cache/daytonas; EXPORT: build/daytonasaturn/romdata/export, for each course's cells. All of it is
# ROM-derived: keep it under build/. Run by `make game`.
set -eu
what=$1; images=$(realpath "$2"); root=$(realpath "$(dirname "$0")/../..")
cd "$(dirname "$0")/../../extern/daytona-arcade-recomp/platform/dreamcast-native"
case $what in
packs)
    export=$(realpath "$3" 2>/dev/null || realpath "$root/$3"); out=$root/$4; mkdir -p "$out"
    rm -f "$out"/*.dnd "$out"/*.dnc "$out"/*.dnr "$out"/*.dnp "$out"/*.dnv
    python3 tools/prepare_drive.py "$images" "$out/drive.dnd"
    for c in 0 1 2; do
        python3 tools/prepare_contact.py "$images" $c "$out/course$c.dnc"
        python3 tools/prepare_road.py "$images" $c "$out/course$c.dnr"
        for r in 0 1 2 3 4 5 6 7; do python3 tools/prepare_path.py "$images" $c $r "$out/course$c-route$r.dnp"; done
    done
    python3 tools/prepare_visibility.py "$images" 0 "$export/cells240" "$out/scenery.dnv"
    python3 tools/prepare_visibility.py "$images" 1 "$export/cells1" "$out/course1.dnv"
    python3 tools/prepare_visibility.py "$images" 2 "$export/cells2" "$out/course2.dnv" ;;
headers)
    out=$root/$3
    for d in intro podium-data race-start-data record-data intent-data result-data name; do mkdir -p "$out/$d"; rm -f "$out/$d"/*.h; done
    python3 tools/prepare_intro.py "$images" "$out/intro/intro_drive_data.h" --race-cars
    python3 tools/prepare_intro.py "$images" "$out/podium-data/podium_data.h" --podium --courses 0,1,2
    python3 tools/prepare_intro.py "$images" "$out/race-start-data/race_start_data.h" --race-start --courses 0,1,2
    python3 tools/prepare_race_records.py "$images/program.bin" "$out/record-data/race_record_data.h" --name-output "$out/name/name_entry_data.h"
    python3 tools/prepare_race_intents.py "$images/program.bin" "$out/intent-data/race_intent_data.h"
    python3 tools/prepare_result_actor.py "$images/program.bin" "$out/result-data/result_actor_data.h" ;;
*)  sed -n 2,10p "$root/tools/native/build_native.sh"; exit 1 ;;
esac
