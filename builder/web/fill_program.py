#!/usr/bin/env python3
"""The arcade's tables, from the headers the converters made, into the game's program, which came with them blank.

  fill_program.py PROGRAM.ELF TABLES.JSON OUT.ELF HEADER...

TABLES.JSON (builder/program.py): "types", each ["i", size], ["f", size], ["p", 4], ["a", size, count, type] or
["s", size, [[member, offset, type], ...]]; "tables", name -> [place in the file, address, type]; "names", what a header
calls a table that goes under another name. The headers' tables are plain C initializers.
"""
import json
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [os.path.join(HERE, "native"), os.path.join(HERE, "../../tools/native")]      # on the page, in the repository
from arcade_tables import definitions, tokens  # noqa: E402

def constants(text, known):
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    for m in re.finditer(r"^#define\s+(\w+)\s+([^\n]*)", text, re.M):
        try:
            known[m.group(1)] = number(tokens(m.group(2)), known)
        except (AssertionError, KeyError, SyntaxError, ValueError, TypeError):
            pass                           # (no constant: a macro of the game's)
    for m in re.finditer(r"enum\s*\{(.*?)\}", text, re.S):
        last = -1
        for item in m.group(1).split(","):
            if item.strip():
                name, _, value = item.partition("=")
                last = number(tokens(value), known) if value else last + 1
                known[name.strip()] = last


def number(expression, known):
    """A constant expression's value: C's numbers and names, their arithmetic and casts."""
    out = []
    e = list(expression)
    i = 0
    while i < len(e):
        t = e[i]
        if t[0].isdigit() or (t[0] == "." and len(t) > 1):
            if t[:2] in ("0x", "0X") and "p" in t.lower():
                out.append(repr(float.fromhex(t.rstrip("fFlL"))))
            elif t[:2] in ("0x", "0X"):
                out.append(str(int(t.rstrip("uUlL"), 16)))
            else:
                t = t.rstrip("fFuUlL")
                out.append(repr(float(t)) if "." in t or "e" in t.lower() else str(int(t, 8) if len(t) > 1 and t[0] == "0" else int(t)))
        elif t in ("UINT32_C", "UINT16_C", "INT32_C", "UINT8_C"):
            pass
        elif re.fullmatch(r"\w+", t):
            out.append(repr(known[t]))
        elif t == "(" and i + 2 < len(e) and e[i + 2] == ")" and re.fullmatch(r"u?int\d+_t|float|int|unsigned", e[i + 1]):
            i += 2
        else:
            assert t in "()+-*/|&<>~", t
            out.append(t)
        i += 1
    return eval(" ".join(out), {"__builtins__": {}})


class Program:
    def __init__(self, elf, info):
        self.elf, self.types, self.tables = elf, info["types"], info["tables"]
        self.known, self.filled = {f"UINT{n}_MAX": (1 << n) - 1 for n in (8, 16, 32)}, set()

    def number(self, expression):
        e = re.sub(r"sizeof \( (\w+) (\[ 0 \] )?\)", lambda m: str(self.types[self.tables[m[1]][2]][1] // (self.types[self.tables[m[1]][2]][2] if m[2] else 1)),
                   " ".join(expression))
        return number(tokens(e), self.known)

    def write(self, at, kind, value):
        """`value` (initializer()) as type `kind` at `at` in the file."""
        t = self.types[kind]
        if t[0] in "ifp":
            while isinstance(value, list):
                assert len(value) <= 1, value
                value = value[0][1] if value else ("0",)
            if t[0] == "p":
                self.elf[at:at + 4] = struct.pack(">I", self.address(value))
            elif t[0] == "f":
                self.elf[at:at + t[1]] = struct.pack({4: ">f", 8: ">d"}[t[1]], self.number(value))
            else:
                v = self.number(value)
                assert v == int(v), value
                self.elf[at:at + t[1]] = (int(v) & ((1 << 8 * t[1]) - 1)).to_bytes(t[1], "big")
            return
        if isinstance(value, str):
            assert t[0] == "a" and len(value) <= t[1]
            self.elf[at:at + t[1]] = value.encode("latin-1").ljust(t[1], b"\0")
            return
        rest = self.fill(at, kind, value)
        assert not rest, ("too many values", rest[:3])

    def fill(self, at, kind, values):
        """An array's or a struct's members from a list: an inner one without braces of its own takes what it needs."""
        t, values = self.types[kind], list(values)
        members = {name: k for k, (name, _, _) in enumerate(t[2])} if t[0] == "s" else {}
        k = 0
        while values and k < (t[2] if t[0] == "a" else len(t[2])):
            name, value = values[0]
            if name is not None:
                if name not in members:
                    break
                k = members[name]
            off, sub = (k * self.types[t[3]][1], t[3]) if t[0] == "a" else t[2][k][1:]
            if self.types[sub][0] in "as" and isinstance(value, tuple):
                values = self.fill(at + off, sub, values)
            else:
                self.write(at + off, sub, value)
                values.pop(0)
            k += 1
        return values

    def address(self, expression):
        e = [x for x in expression if x != "&"]
        if len(e) == 1 and e[0] in self.tables:
            return self.tables[e[0]][1]
        assert e in (["0"], ["NULL"]), expression
        return 0

    def header(self, text, names):
        constants(text, self.known)
        for d in definitions(text):
            name = names.get(d["name"], d["name"]) if names is not None else d["name"]
            if name in self.tables:        # (the linker left out what the game does not use)
                self.write(self.tables[name][0], self.tables[name][2], d["value"])
                self.filled.add(name)


def main():
    source, info, out, *headers = sys.argv[1:]
    info = json.load(open(info))
    p = Program(bytearray(open(source, "rb").read()), info)
    for h in headers:
        text = open(h).read()
        if "/JPN/" in h:                   # the Japanese HUD's: three of its tables, under names of their own
            other = Program(p.elf, {**info, "tables": {k: v for k, v in info["tables"].items() if k.endswith("_jp")}})
            other.header(text, {k[:-3]: k for k in other.tables})
            p.filled |= other.filled
        else:
            p.header(text, None)
    if p.filled != set(info["tables"]):
        sys.exit("tables not found: %s" % ", ".join(sorted(set(info["tables"]) - p.filled)))
    open(out, "wb").write(p.elf)
    print("%d tables, %d bytes" % (len(p.filled), sum(p.types[t][1] for _, _, t in p.tables.values())))


if __name__ == "__main__":
    main()
