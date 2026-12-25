#!/usr/bin/env python3
"""The tables that the converters make out of the ROM set (cameras, the pit stop, the HUD's places, ...), apart from the code.

  arcade_tables.py OUT_DIR NAME HEADER...

The headers are plain C: `static const` tables and their counts. OUT_DIR gets each of them with the tables declared only
(extern), for the sources to include, and NAME.c with the tables themselves, one object. So the compiled code holds none of the
arcade's numbers: they are in one place of the program, whoever builds it, and the program is the same everywhere.
"""
import os
import re
import sys

TOKEN = re.compile(r'\s+|/\*.*?\*/|//[^\n]*|("(?:[^"\\]|\\.)*")|(0[xX][0-9a-fA-F]*\.?[0-9a-fA-F]*(?:[pP][-+]?\d+)?[fFuUlL]*|\d+\.?\d*(?:[eE][-+]?\d+)?[fFuUlL]*|\.\d+(?:[eE][-+]?\d+)?[fF]?)'
                   r"|([A-Za-z_]\w*)|(.)", re.S)
START = re.compile(r"(?<![\w])((?:static|const|alignas\(\d+\)|_Alignas\(\d+\))\s+){2,}")


def tokens(text):
    return [m.group(0) for m in TOKEN.finditer(text) if m.group(1) or m.group(2) or m.group(3) or m.group(4)]


def initializer(t, i):
    """({...} as a list of (member or None, value), a string, or an expression's tokens; the next token's place)."""
    if t[i] == "{":
        out, i = [], i + 1
        while t[i] != "}":
            name = None
            if t[i] == "." and t[i + 2] == "=":
                name, i = t[i + 1], i + 3
            value, i = initializer(t, i)
            out.append((name, value))
            if t[i] == ",":
                i += 1
        return out, i + 1
    if t[i][0] == '"':
        s = ""
        while i < len(t) and t[i][0] == '"':
            s, i = s + t[i][1:-1], i + 1
        assert "\\" not in s
        return s, i
    e, depth = [], 0
    while i < len(t) and not (depth == 0 and t[i] in ",}"):
        depth += (t[i] in "([") - (t[i] in ")]")
        e.append(t[i])
        i += 1
    return tuple(e), i


def definitions(text):
    """The tables a header defines: where each is in the text, its name, type, dimensions and value."""
    out, at = [], 0
    for m in START.finditer(text):
        if m.start() < at or "static" not in m.group(0):
            continue
        eq = text.index("=", m.end())
        head = text[m.end():eq]
        depth, i = 0, eq
        while text[i] != ";" or depth:          # (no table's text holds a brace or a semicolon)
            depth += (text[i] == "{") - (text[i] == "}")
            i += 1
        head = head.replace("const ", "", 1) if head.startswith("const ") else head
        n = re.match(r"(.*?)(\w+)\s*((?:\[[^\]]*\]\s*)*)$", head.strip(), re.S)
        align = re.search(r"_?[Aa]lignas\(\d+\)", m.group(0))
        init = text[eq + 1:i].strip()
        out.append(dict(start=m.start(), end=i + 1, type=n.group(1).strip(), name=n.group(2), dims=n.group(3).strip(),
                        align=align.group(0) if align else "", init=init, value=initializer(tokens(init), 0)[0]))
        at = i + 1
    return out


def split(text):
    """A header with its tables only declared; the tables, as C; their names."""
    declared, tables, names, at = [], [], [], 0
    for d in definitions(text):
        dims = d["dims"]
        if dims.startswith("[]"):
            dims = "[%d]" % (len(d["value"]) + isinstance(d["value"], str)) + dims[2:]
        declared += [text[at:d["start"]], f"extern const {d['align']} {d['type']} {d['name']}{dims};"]
        tables.append(f"{d['align']} __typeof__({d['name']}) {d['name']} = {d['init']};")
        names.append(d["name"])
        at = d["end"]
    return "".join(declared) + text[at:], tables, names


def main():
    out, name, *headers = sys.argv[1:]
    os.makedirs(out, exist_ok=True)
    body = ["/* The arcade's tables: tools/native/arcade_tables.py */"]
    for h in headers:
        with open(h) as f:
            declared, tables, _ = split(f.read())
        with open(os.path.join(out, os.path.basename(h)), "w") as f:
            f.write(declared)
        body += [f'#include "{os.path.basename(h)}"', *tables]
    with open(os.path.join(out, name + ".c"), "w") as f:
        f.write("\n".join(body) + "\n")


if __name__ == "__main__":
    main()
