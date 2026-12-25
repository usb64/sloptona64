#!/usr/bin/env python3
"""The game's program without the arcade's tables, and what the page needs to put them in.

  program.py        (after `make game REGION=USA`)

The Makefile keeps the tables made from the ROM set in objects of their own (tools/native/arcade_tables.py): here their bytes are
blanked in the very program it built. The page makes the headers of tables from the visitor's ROM set, and web/fill_program.py
writes their numbers back in: the same program again. Writes build/builder/program/: program.elf (stripped, blank), program.sym,
program.fns, tables.json (each table's place and type).
"""
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys

from elftools.elf.elffile import ELFFile

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent
OUT = REPO / "build/builder/program"
sys.path.insert(0, str(HERE / "web"))
sys.path.insert(0, str(REPO / "tools/native"))
import arcade_tables  # noqa: E402

N = "build/romdata/native/headers"
HEADERS = [f"{N}/intro/intro_drive_data.h", f"{N}/podium-data/podium_data.h", f"{N}/race-start-data/race_start_data.h",
           f"{N}/record-data/race_record_data.h", f"{N}/name/name_entry_data.h", f"{N}/intent-data/race_intent_data.h",
           f"{N}/result-data/result_actor_data.h", f"{N}/name-layout/name_data.h", f"{N}/attract-2d/attract_2d_data.h",
           "build/romdata/export/USA/hud/hud_data.h", "build/game/gen/hud_data_jp.h", "build/game/gen/player_wheels.h"]


def layout(dwarf, first):
    """Each table's type as a tree (fill_program.py), from the tables' object; the types are numbered from `first`."""
    types, seen = [], {}

    def of(die):
        while die.tag in ("DW_TAG_typedef", "DW_TAG_const_type", "DW_TAG_volatile_type"):
            die = die.get_DIE_from_attribute("DW_AT_type")
        if die.offset in seen:
            return seen[die.offset]
        a = die.attributes
        size = a["DW_AT_byte_size"].value if "DW_AT_byte_size" in a else 0
        if die.tag == "DW_TAG_base_type":
            t = ["f" if a["DW_AT_encoding"].value == 4 else "i", size]
        elif die.tag == "DW_TAG_enumeration_type":
            t = ["i", size]
        elif die.tag == "DW_TAG_pointer_type":
            t = ["p", 4]
        elif die.tag == "DW_TAG_array_type":
            t = of(die.get_DIE_from_attribute("DW_AT_type"))
            for child in reversed([c for c in die.iter_children() if c.tag == "DW_TAG_subrange_type"]):
                n = child.attributes["DW_AT_upper_bound"].value + 1
                types.append(["a", types[t - first][1] * n, n, t])
                t = first + len(types) - 1
            seen[die.offset] = t
            return t
        elif die.tag == "DW_TAG_structure_type":
            t = ["s", size, [[c.attributes["DW_AT_name"].value.decode(), c.attributes["DW_AT_data_member_location"].value,
                              of(c.get_DIE_from_attribute("DW_AT_type"))] for c in die.iter_children() if c.tag == "DW_TAG_member"]]
        else:
            sys.exit(f"a table holds a {die.tag}")
        types.append(t)
        seen[die.offset] = first + len(types) - 1
        return seen[die.offset]

    tables = {}
    for cu in dwarf.iter_CUs():
        for die in cu.iter_DIEs():
            if die.tag == "DW_TAG_variable" and "DW_AT_type" in die.attributes and die.get_parent().tag == "DW_TAG_compile_unit":
                name = die.attributes.get("DW_AT_name")
                if name:
                    t = die.get_DIE_from_attribute("DW_AT_type")
                    if t.tag != "DW_TAG_array_type" or all("DW_AT_upper_bound" in c.attributes for c in t.iter_children()):
                        tables[name.value.decode()] = of(t)
    return types, tables


def main():
    os.chdir(REPO)
    OUT.mkdir(parents=True, exist_ok=True)
    elf, stripped = REPO / "build/sloptona64.elf", OUT / "stripped.elf"
    subprocess.run([pathlib.Path(os.environ.get("N64_INST", "/opt/libdragon")) / "bin/mips64-elf-strip", "-s", "-o", stripped, elf], check=True)
    names, seen = [], []
    for h in HEADERS:
        declared, _, defined = arcade_tables.split((REPO / h).read_text())
        names += defined
        seen += [f"{pathlib.Path(h).name}: {line.strip()}" for line in declared.splitlines() if re.match(r"\s*(#define \w+ |enum|[A-Z_0-9]+=)", line)]
    (OUT / "constants.txt").write_text("\n".join(seen) + "\n")      # what the program does see: counts and places, to look over

    # Where each table is: its symbol in the whole program, its place in the stripped one's file.
    types, kinds = [], {}
    for o in ("race_tables", "game_tables"):
        with open(REPO / f"build/tables/{o}.o", "rb") as f:
            more, found = layout(ELFFile(f).get_dwarf_info(), len(types))
        types += more
        kinds.update(found)
    with open(elf, "rb") as f, open(stripped, "rb") as g:
        symbols = {s.name: s for s in ELFFile(f).get_section_by_name(".symtab").iter_symbols()}
        segments = [(p["p_vaddr"] & 0xffffffff, p["p_filesz"], p["p_offset"]) for p in ELFFile(g).iter_segments() if p["p_type"] == "PT_LOAD"]
    program = bytearray(stripped.read_bytes())
    real, tables = bytes(program), {}
    for name in names:
        if name not in symbols:
            continue
        address, size = symbols[name]["st_value"] & 0xffffffff, symbols[name]["st_size"]
        assert size == types[kinds[name]][1], name
        start, _, offset = next(s for s in segments if s[0] <= address < s[0] + s[1])
        at = offset + address - start
        tables[name] = [at, address, kinds[name]]
        program[at:at + size] = bytes(size)
    (OUT / "program.elf").write_bytes(program)
    shutil.copyfile(f"{elf}.sym", OUT / "program.sym")
    shutil.copyfile(f"{elf}.fns", OUT / "program.fns")
    (OUT / "tables.json").write_text(json.dumps({"types": types, "tables": tables}))
    print("%d tables, %d not used by the game" % (len(tables), len(names) - len(tables)))
    # The check: the tables put back in from the headers, as the page does it, must give the program as it was compiled.
    subprocess.run([sys.executable, str(HERE / "web/fill_program.py"), str(OUT / "program.elf"), str(OUT / "tables.json"), str(OUT / "filled.elf"),
                    *HEADERS[:-3], HEADERS[-3], "build/romdata/export/JPN/hud/hud_data.h", HEADERS[-1]], check=True)
    if (OUT / "filled.elf").read_bytes() != real:
        sys.exit("the filled program is not the compiled one")
    print("filled: the same program")


if __name__ == "__main__":
    main()
