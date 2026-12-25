#!/usr/bin/env python3
"""recipe.py's steps with this machine's own tools: the check of the recipe, and its record of which files are read.

  run_native.py ROOT [STEP...]      ROOT gets the scripts, the images and everything the steps make

ROOT/log/STEP.txt: what the step wrote; STEP.read: the files its Python read; times.json.
"""
import json
import os
import pathlib
import shutil
import subprocess
import sys
import time
from concurrent.futures import FIRST_COMPLETED, ThreadPoolExecutor, wait

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import recipe  # noqa: E402
import scripts  # noqa: E402

REPO = pathlib.Path(__file__).resolve().parent.parent
WRAP = """import sys, runpy, os
log = open(sys.argv[1], 'a')
root = os.getcwd()
def hook(event, args):
    if event == 'open' and isinstance(args[0], str) and args[1] is not None and 'r' in args[1] and '+' not in args[1]:
        p = os.path.abspath(args[0])
        if p.startswith(root + '/build/'): log.write(p[len(root) + 1:] + '\\n')
sys.addaudithook(hook)
sys.argv = sys.argv[2:]
sys.path[0] = os.path.dirname(os.path.abspath(sys.argv[0]))
runpy.run_path(sys.argv[0], run_name='__main__')
"""


def main():
    root = pathlib.Path(sys.argv[1]).resolve()
    only = sys.argv[2:]
    for name, data in scripts.files().items():
        (root / name).parent.mkdir(parents=True, exist_ok=True)
        (root / name).write_bytes(data)
    (root / "log").mkdir(exist_ok=True)
    images = root / recipe.R
    if not images.exists():
        images.parent.mkdir(parents=True, exist_ok=True)
        images.symlink_to(REPO / recipe.UP / "build/rom_cache/daytona93")
    native = REPO / "build/builder/native"
    tools = {"m2segment": native / "m2segment", "render_audio": native / "render_audio", "engine_layers": REPO / "tools/render_audio/engine_layers",
             **{t: "/opt/libdragon/bin/" + t for t in ("audioconv64", "mkdfs", "n64elfcompress", "n64tool", "ed64romconfig")}}
    (root / "wrap.py").write_text(WRAP)
    times_path = root / "times.json"
    times = json.loads(times_path.read_text()) if times_path.exists() else {}

    def run(s):
        start = time.time()
        name = s["id"]
        with open(root / "log" / (name + ".txt"), "w") as log:
            (root / "log" / (name + ".read")).unlink(missing_ok=True)
            for o in s["out"]:
                (root / o).parent.mkdir(parents=True, exist_ok=True)
                if (root / o).is_dir() and not o.endswith("filesystem"):
                    shutil.rmtree(root / o)
                elif (root / o).is_file():
                    (root / o).unlink()
            if name.startswith("rom"):
                shutil.rmtree(root / recipe.PACKED, ignore_errors=True)
            for c in s["cmds"]:
                if c[0] == "write":
                    (root / c[1]).parent.mkdir(parents=True, exist_ok=True)
                    (root / c[1]).write_text(c[2])
                    continue
                if c[0] == "copy":
                    (root / c[2]).parent.mkdir(parents=True, exist_ok=True)
                    (shutil.copytree if (root / c[1]).is_dir() else shutil.copyfile)(root / c[1], root / c[2], **({"dirs_exist_ok": True} if (root / c[1]).is_dir() else {}))
                    continue
                if c[0] == "pack":
                    for f in [f for pattern in c[3:] for f in (root / c[1]).glob(pattern)]:
                        to = root / c[2] / f.relative_to(root / c[1])
                        subprocess.run(["/opt/libdragon/bin/mkasset", "-c", "1", "-w", "16", "-o", to.parent, f], check=True, stdout=log)
                    continue
                args = [str(tools.get(a, a)) for a in c]
                for a in args:      # the folders of what it writes
                    if a.startswith("build/") and "." in a.rsplit("/", 1)[-1]:
                        (root / a).parent.mkdir(parents=True, exist_ok=True)
                if c[0] == "py":
                    args = [sys.executable, "-B", "wrap.py", f"log/{name}.read", *args[1:]]
                if c[0] == "render_audio":
                    (root / c[2]).mkdir(parents=True, exist_ok=True)
                if "--dump-2d" in c or "--dump-frames" in c:
                    (root / c[c.index("--dump-2d" if "--dump-2d" in c else "--dump-frames") + 1]).mkdir(parents=True, exist_ok=True)
                subprocess.run(args, cwd=root, stdout=log, stderr=subprocess.STDOUT, check=True,
                               env={**os.environ, "OPENBLAS_NUM_THREADS": "1", "OMP_NUM_THREADS": "1"})
        times[name] = round(time.time() - start, 2)
        return name

    steps = [s for s in recipe.STEPS if not only or s["id"] in only]
    made = {o: s["id"] for s in recipe.STEPS for o in s["out"]}

    def wants(s):
        return {w for n in s["needs"] for o, w in made.items() if o == n or n.startswith(o + "/") or o.startswith(n + "/")}
    todo, done, running = {s["id"]: s for s in steps}, {s["id"] for s in recipe.STEPS} - {s["id"] for s in steps}, {}
    failed = False
    with ThreadPoolExecutor(int(os.environ.get("JOBS", "4"))) as pool:
        while todo or running:
            if not failed:
                for name in [n for n, s in todo.items() if wants(s) <= done]:
                    running[pool.submit(run, todo.pop(name))] = name
            if not running:
                break
            for f in wait(running, return_when=FIRST_COMPLETED)[0]:
                name = running.pop(f)
                if f.exception():
                    failed = True
                    print("FAILED", name, f.exception())
                    print((root / "log" / (name + ".txt")).read_text()[-1500:])
                else:
                    done.add(name)
                    print(name, times[name], flush=True)
                    kept = json.loads(times_path.read_text()) if times_path.exists() else {}   # (another run's beside this one)
                    times_path.write_text(json.dumps({**kept, name: times[name]}, indent=1))
    sys.exit(failed or bool(todo))


if __name__ == "__main__":
    main()
