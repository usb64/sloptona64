"""Python's side of the page: what the scripts expect of a computer and a browser does not have (other programs, threads)."""
import concurrent.futures
import contextlib
import hashlib
import io
import os
import runpy
import shutil
import subprocess
import sys

import builder_host
from pyodide.ffi import to_js

ROOT = "/w"
os.makedirs(ROOT, exist_ok=True)
HOME = set(sys.modules)


def run_file(argv, cwd):
    """A script, as `python3 -I script args`: its own folder first for imports, and none of another script's modules."""
    keep = sys.argv, sys.path[:], os.getcwd(), {n: m for n, m in sys.modules.items() if n not in HOME}
    for name, module in keep[3].items():
        if str(getattr(module, "__file__", None) or "").startswith(ROOT):
            del sys.modules[name]
    os.chdir(cwd)
    sys.argv = [str(a) for a in argv]
    sys.path.insert(0, os.path.dirname(os.path.abspath(sys.argv[0])))
    code = 0
    try:
        runpy.run_path(sys.argv[0], run_name="__main__")
    except SystemExit as e:
        if e.code not in (None, 0):
            raise RuntimeError(str(e.code)) from None
    finally:
        for name in [n for n, m in sys.modules.items() if str(getattr(m, "__file__", None) or "").startswith(ROOT)]:
            del sys.modules[name]
        sys.argv, sys.path[:] = keep[0], keep[1]
        os.chdir(keep[2])
    return code


def run(args, check=False, capture_output=False, text=False, cwd=None, stdout=None, stderr=None, env=None, input=None, **other):
    args, cwd = [os.fspath(a) if not isinstance(a, str) else a for a in args], os.path.abspath(cwd or os.getcwd())
    name, out = os.path.basename(args[0]), io.StringIO()
    if args[0] == sys.executable:
        with contextlib.redirect_stdout(out) if capture_output or stdout is not None else contextlib.nullcontext():
            run_file([a for a in args[1:] if a != "-I"], cwd)
    elif name == "audioconv64":
        where = args[args.index("-o") + 1]
        os.makedirs(os.path.join(cwd, where), exist_ok=True)
        builder_host.tool(name, to_js(args[1:]), cwd, os.path.normpath(os.path.join(cwd, where)))
    elif name == "draw_order":
        if len(args) > 4:       # the order of the scenery's drawing, worked out beforehand for this very file
            with open(args[1], "rb") as f:
                key = hashlib.sha256(f.read()).hexdigest()[:16]
            course = os.path.basename(args[1])[:7]
            order = builder_host.order(course, key)
            if order is None:
                raise RuntimeError("the scenery came out different from what the builder expects (%s)" % key)
            if not order.exact:         # another browser's rounding: the same faces, a number's last digit apart (checked by their count)
                print("a near-identical scene (%s %s)" % (course, key))
            order = order.bytes
            with open(args[4], "wb") as f:
                f.write(order.to_bytes())
    else:
        raise FileNotFoundError(name)
    return subprocess.CompletedProcess(args, 0, out.getvalue() if text else out.getvalue().encode(), "" if text else b"")


class Inline:
    """ThreadPoolExecutor without threads: each job at once."""

    def __init__(self, *_, **__):
        pass

    def __enter__(self):
        return self

    def __exit__(self, *_):
        return False

    def map(self, fn, *rows):
        return [fn(*r) for r in zip(*rows)]

    def submit(self, fn, *args, **kwargs):
        done = concurrent.futures.Future()
        done.set_result(fn(*args, **kwargs))
        return done

    def shutdown(self, *_, **__):
        pass


subprocess.run = run
subprocess.check_call = lambda args, **k: run(args, **k).returncode
concurrent.futures.ThreadPoolExecutor = concurrent.futures.ProcessPoolExecutor = Inline
sys.executable = sys.executable or "/usr/bin/python3"


def run_script(argv):
    run_file(list(argv), ROOT)


def clean():
    os.chdir("/")
    shutil.rmtree(ROOT)
    os.makedirs(ROOT)
