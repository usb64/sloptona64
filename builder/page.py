#!/usr/bin/env python3
"""The page: everything it needs in one HTML file.

  page.py OUT.html        (after stage.sh, wasm.sh and program.py: README.md)

Also writes the kit (the page's embedded files, before packing) to build/builder/kit.bin and kit.json, for the tests.
"""
import base64
import gzip
import hashlib
import json
import os
import pathlib
import re
import subprocess
import sys
import zipfile
import io

import recipe
import scripts

HERE = pathlib.Path(__file__).resolve().parent
REPO = HERE.parent
OUT = REPO / "build/builder"
WASM = OUT / "wasm"
PY = pathlib.Path(os.environ["PYODIDE"])
TOOLS = ("m2segment", "render_audio", "engine_layers", "audioconv64", "mkasset", "mkdfs", "n64elfcompress", "n64tool", "ed64romconfig")


def once(text, old, new):
    assert text.count(old) >= 1, old
    return text.replace(old, new)


def slim(path, drop):
    """A zip again without what `drop` matches, stored: the whole kit is packed once."""
    out = io.BytesIO()
    with zipfile.ZipFile(path) as z, zipfile.ZipFile(out, "w", zipfile.ZIP_STORED) as w:
        for i in z.infolist():
            if not re.search(drop, i.filename):
                w.writestr(zipfile.ZipInfo(i.filename), z.read(i))
    return out.getvalue()


def kit():
    files = {}
    for t in TOOLS:
        # Started by worker.js at once, not by a promise: with that its start would run before it has the program's functions.
        files[f"tools/{t}.js"] = once((WASM / f"{t}.js").read_text(),
            "if(instantiateWasm)return new Promise(resolve=>{instantiateWasm(info,(inst,mod)=>{0;resolve(receiveInstance(inst))})});",
            "if(instantiateWasm){let got;instantiateWasm(info,inst=>{got=receiveInstance(inst)});return got}").encode()
        files[f"tools/{t}.wasm"] = (WASM / f"{t}.wasm").read_bytes()
    files["tools/unpack.js"] = ((WASM / "unpack.js").read_text() + (HERE / "web/unpack.js").read_text()).encode()
    files["tools/unpack.wasm"] = (WASM / "unpack.wasm").read_bytes()
    asm = once((PY / "pyodide.asm.mjs").read_text(), "import.meta.url", "self.location.href")
    asm = once(asm, "export default _createPyodideModule;", "self._createPyodideModule=_createPyodideModule;")
    files["py/pyodide.asm.js"] = asm.encode()
    files["py/pyodide.js"] = ("(()=>{" + re.sub(r"export\{(\w+) as loadPyodide,\w+ as version\};\s*(//# source.*)?", r"self.loadPyodide=\1;",
                                               once((PY / "pyodide.mjs").read_text(), "if(r&&ae())", "if(false)")) + "})();").encode()
    assert b"self.loadPyodide=" in files["py/pyodide.js"]
    files["py/pyodide.asm.wasm"] = (PY / "pyodide.asm.wasm").read_bytes()
    files["py/python_stdlib.zip"] = slim(PY / "python_stdlib.zip", r"^$")
    files["py/numpy.zip"] = slim(PY / "numpy-2.4.6-cp314-cp314-pyemscripten_2026_0_wasm32.whl", r"/tests/|\.pyi$|/f2py/|\.h$|\.a$")
    files["py/pillow.zip"] = slim(PY / "pillow-12.2.0-cp314-cp314-pyemscripten_2026_0_wasm32.whl", r"\.pyi$")
    lock = json.loads((PY / "lock-314.0.8.json").read_text())
    files["py/lock.json"] = json.dumps({**lock, "packages": {}}).encode()
    files["shim.py"] = (HERE / "web/shim.py").read_bytes()
    for p in (HERE / "data").glob("*.order"):
        files[f"orders/{p.name}"] = p.read_bytes()
    for name, data in scripts.files().items():
        if name != "game/art/cat.png":
            files[f"files/{name}"] = data
    for s in recipe.STEPS:      # ready-made: nothing of the arcade's in them (the menus' own pictures, the rain)
        if s["ready"]:
            for o in s["out"]:
                files[f"files/{o}"] = (REPO / o).read_bytes()
    return files


def notices():
    return (REPO / "LICENSE").read_text() + "\n" + (REPO / "NOTICES.txt").read_text().replace("&", "&amp;").replace("<", "&lt;")


def main():
    files = kit()
    index, at = {}, 0
    for name, data in files.items():
        index[name] = [at, len(data)]
        at += len(data)
    blob = b"".join(files.values())
    OUT.joinpath("kit.bin").write_bytes(blob)
    OUT.joinpath("kit.json").write_text(json.dumps(index))
    times = json.loads((HERE / "data/times.json").read_text())       # seconds a step took on the page, and its memory in MB (test/steps.mjs)
    memory = json.loads((HERE / "data/memory.json").read_text())
    steps = [{**{k: v for k, v in s.items() if k != "ready"}, "weight": round(times.get(s["id"], 5), 1), "memory": memory.get(s["id"], 400)} for s in recipe.STEPS if not s["ready"]]
    OUT.joinpath("steps.json").write_text(json.dumps(steps))
    packed = gzip.compress(blob, 9, mtime=0)

    page = {"index": index, "size": len(blob), "steps": steps, "worker": (HERE / "web/worker.js").read_text(),
            "expected": json.loads((OUT / "expected.json").read_text())}
    script = "'use strict';\n{\n" + (HERE / "web/inputs.js").read_text().replace("'use strict';\n", "").replace("if (typeof module === 'object')", "if (false)")
    script += (HERE / "web/show.js").read_text()
    script += once((HERE / "web/app.js").read_text(), "/*PAGE*/{}", json.dumps(page).replace("</", "<\\/").replace("<!--", "<\\!--")) + "}\n"
    assert "</script" not in script and "<!--" not in script
    digest = base64.b64encode(hashlib.sha256(script.encode()).digest()).decode()
    csp = (f"default-src 'none'; script-src 'sha256-{digest}' 'wasm-unsafe-eval' blob:; worker-src blob:; style-src 'unsafe-inline'; img-src data:; font-src data:; "
           "connect-src 'none'; form-action 'none'; base-uri 'none'")
    commit = subprocess.run(["git", "rev-parse", "--short=7", "HEAD"], cwd=REPO, capture_output=True, text=True, check=True).stdout.strip()
    html = (HERE / "web/index.html").read_text()
    data = lambda file, kind: f"data:{kind};base64," + base64.b64encode((HERE / "web" / file).read_bytes()).decode()
    for name, value in (("LOGO", data("logo.png", "image/png")), ("HEAVY", data("heavy.ttf", "font/ttf")), ("SMALL", data("small.ttf", "font/ttf")), ("NOTICES", notices()), ("CSP", csp),
                        ("COMMIT", commit), ("SCRIPT", script), ("KIT", base64.b64encode(packed).decode())):
        assert html.count(f"@{name}@") == 1, name
        html = html.replace(f"@{name}@", value)
    pathlib.Path(sys.argv[1]).write_text(html, newline="\n")
    print("kit: %d files, %.1f MB, %.1f MB packed; the page: %.1f MB" % (len(files), len(blob) / 1e6, len(packed) / 1e6, len(html) / 1e6))


if __name__ == "__main__":
    main()
