#!/usr/bin/env python3
"""Upstream's gameplay packs, big-endian for the N64.

    convert_packs.py IN_DIR OUT_DIR

IN_DIR: the packs of upstream's asset recipe (platform/dreamcast-native/
recipes/build_assets.sh, steps rom_packs and course*_packs): drive.dnd,
courseN.dnc/.dnr, courseN-routeR.dnp, scenery.dnv and courseN.dnv, all
little-endian, read straight into upstream's structs. Each is written to
OUT_DIR with every scalar byte-swapped, so the same loaders read it on the
VR4300 (with patches/upstream/0004-big-endian-packs.patch, which lets them).

The structs' layouts are not written down here: tools/native/pack_types.c is
compiled for the N64's ABI with debug information, and the DWARF of every
struct gives each scalar's offset and size (pyelftools). The packs' regions
(headers, struct arrays, halfword and word tables) follow the loaders in
platform/dreamcast-native/code/{drive,contact,road,path,visibility}.c. A
region left unswapped would fail the loaders' own checks or the lockstep
comparison (tools/native/README.md).
"""
import glob
import os
import struct
import subprocess
import sys
import tempfile

from elftools.elf.elffile import ELFFile

HERE = os.path.dirname(os.path.abspath(__file__))
DN = os.path.join(HERE, "..", "..", "extern", "daytona-arcade-recomp", "platform", "dreamcast-native")
N64_INST = os.environ.get("N64_INST", "/opt/libdragon")


def struct_layouts():
    """name -> (size, [(offset, scalar size)]) for the typedef'd structs."""
    with tempfile.TemporaryDirectory() as tmp:
        obj = os.path.join(tmp, "pack_types.o")
        subprocess.run([os.path.join(N64_INST, "bin", "mips64-elf-gcc"), "-march=vr4300", "-mabi=o64", "-std=gnu17",
                        "-g", "-O0", "-c", "-I" + os.path.join(DN, "include"),
                        os.path.join(HERE, "pack_types.c"), "-o", obj], check=True)
        with open(obj, "rb") as f:
            elf = ELFFile(f)
            dwarf = elf.get_dwarf_info()
            typedefs = {}
            for cu in dwarf.iter_CUs():
                for die in cu.iter_DIEs():
                    if die.tag == "DW_TAG_typedef" and "DW_AT_name" in die.attributes:
                        typedefs[die.attributes["DW_AT_name"].value.decode()] = die
            return {name: flatten(die) for name, die in typedefs.items() if name.startswith("nm_")}


def strip(die):
    while die.tag in ("DW_TAG_typedef", "DW_TAG_const_type", "DW_TAG_volatile_type"):
        die = die.get_DIE_from_attribute("DW_AT_type")
    return die


def flatten(die, base=0):
    """(size, [(offset, scalar size)]) of a type."""
    die = strip(die)
    if die.tag == "DW_TAG_base_type" or die.tag == "DW_TAG_enumeration_type":
        size = die.attributes["DW_AT_byte_size"].value
        return size, ([(base, size)] if size > 1 else [])
    if die.tag == "DW_TAG_pointer_type":
        raise ValueError("pointer in a pack struct")
    if die.tag == "DW_TAG_array_type":
        elem_size, elem = flatten(die.get_DIE_from_attribute("DW_AT_type"))
        counts = []
        for child in die.iter_children():
            if child.tag == "DW_TAG_subrange_type":
                counts.append(child.attributes["DW_AT_upper_bound"].value + 1 if "DW_AT_upper_bound" in child.attributes
                              else child.attributes["DW_AT_count"].value)
        n = 1
        for c in counts:
            n *= c
        out = [(base + i * elem_size + o, s) for i in range(n) for o, s in elem]
        return elem_size * n, out
    if die.tag == "DW_TAG_structure_type":
        out = []
        for child in die.iter_children():
            if child.tag != "DW_TAG_member":
                continue
            if "DW_AT_bit_size" in child.attributes or "DW_AT_data_bit_offset" in child.attributes:
                raise ValueError("bitfield in a pack struct")
            offset = child.attributes["DW_AT_data_member_location"].value
            _, fields = flatten(child.get_DIE_from_attribute("DW_AT_type"), base + offset)
            out += fields
        return die.attributes["DW_AT_byte_size"].value, out
    if die.tag == "DW_TAG_union_type":
        raise ValueError("union in a pack struct")
    raise ValueError("unhandled type %s" % die.tag)


class Pack:
    def __init__(self, data):
        self.data = bytearray(data)
        self.swapped = bytearray(len(data))  # each byte swapped (or declared single bytes) once

    def scalars(self, at, size, count=1):
        for i in range(count):
            p = at + i * size
            self.data[p:p + size] = self.data[p:p + size][::-1]
            self._mark(p, size)
        return at + size * count

    def records(self, at, layout, count):
        size, fields = layout
        for i in range(count):
            for off, s in fields:
                p = at + i * size + off
                self.data[p:p + s] = self.data[p:p + s][::-1]
            self._mark(at + i * size, size)
        return at + size * count

    def bytes_(self, at, count):
        self._mark(at, count)
        return at + count

    def _mark(self, at, n):
        assert at + n <= len(self.data), "region past the end"
        for i in range(at, at + n):
            assert not self.swapped[i], "byte %d swapped twice" % i
            self.swapped[i] = 1

    def finish(self):
        missing = [i for i, v in enumerate(self.swapped) if not v]
        assert not missing, "bytes left unassigned from %d (%d of them)" % (missing[0], len(missing))
        return bytes(self.data)


def le_words(data, n):
    return struct.unpack_from("<%dI" % n, data, 0)


def align(x, a):
    return (x + a - 1) & ~(a - 1)


def drive(data, L):
    p = Pack(data)
    at = p.scalars(0, 4, 4)
    p.records(at, L["nm_drive_params_t"], 1)
    return p.finish()


def contact(data, L):
    h = le_words(data, 8)
    p = Pack(data)
    at = p.scalars(0, 4, 8)
    quad_offset = (32768 + 2 * h[3] + 3) & ~3
    p.scalars(at, 2, quad_offset // 2)
    p.records(at + quad_offset, L["nm_contact_quad_t"], h[4])
    return p.finish()


def road(data, L):
    h = le_words(data, 8)
    p = Pack(data)
    at = p.scalars(0, 4, 8)
    base = 32
    a = p.records(base, L["nm_road_profile_t"], h[3])
    a = p.records(a, L["nm_road_map_t"], h[4])
    a = p.records(a, L["nm_road_awards_t"], 1)
    a = p.scalars(a, 2, h[5])
    payload_base = 164 * h[3] + 4 * h[4] + 4224 + 2 * h[5]
    grid_offset = align(payload_base, 32)
    p.bytes_(a, base + grid_offset - a)
    magic = h[0]
    if h[7]:
        a = p.records(base + grid_offset, L["nm_road_grid_t"], h[7])
        if magic in (0x36524E44, 0x37524E44):
            speeds = grid_offset + 32 * h[7]
            a = p.scalars(base + speeds, 4, h[7])
            start = align(speeds + 4 * h[7], 32)
            p.bytes_(a, base + start - a)
            if magic == 0x37524E44:
                guided = start
                a = p.scalars(base + guided, 4, h[7])
                start = align(guided + 4 * h[7], 32)
                p.bytes_(a, base + start - a)
            p.records(base + start, L["nm_road_start_t"], 1)
    return p.finish()


def path(data, L):
    h = le_words(data, 8)
    p = Pack(data)
    at = p.scalars(0, 4, 8)
    p.records(at, L["nm_path_row_t"], h[5])
    return p.finish()


def visibility(data, L):
    h = le_words(data, 8)
    p = Pack(data)
    base = p.scalars(0, 4, 8)
    p.bytes_(base, 52)                                       # two cell orders of 25 bytes, two zero bytes
    p.records(base + 52, L["nm_scenery_probe_t"], 4 * 12)
    p.records(base + 628, L["nm_scenery_cell_t"], 256)
    p.records(base + 1652, L["nm_scenery_range_t"], h[4])
    return p.finish()


KINDS = {".dnd": drive, ".dnc": contact, ".dnr": road, ".dnp": path, ".dnv": visibility}


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    src, out = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    layouts = struct_layouts()
    for name in sorted(os.listdir(src)):
        kind = KINDS.get(os.path.splitext(name)[1])
        if not kind:
            continue
        data = open(os.path.join(src, name), "rb").read()
        open(os.path.join(out, name), "wb").write(kind(data, layouts))
        print("%s: %d bytes" % (name, len(data)))


if __name__ == "__main__":
    main()
