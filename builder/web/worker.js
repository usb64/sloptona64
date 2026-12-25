// A worker of the page: runs one step of the recipe at a time, with the converters compiled to WebAssembly and the
// Python ones in Pyodide. Everything it reads comes in the messages; it has no network (the page's policy forbids it).
'use strict';
const ROOT = '/w/';
let kit = null, kitBlob = null;          // what the page carries: name -> [offset, size]
const td = new TextDecoder(), te = new TextEncoder();
const kitBytes = name => {
  if (!kit[name]) throw new Error(`the page does not carry ${name}`);
  const [at, size] = kit[name];
  return new Uint8Array(new FileReaderSync().readAsArrayBuffer(kitBlob.slice(at, at + size)));
};
const kitScript = (name, before = '', after = '') => {
  const url = URL.createObjectURL(new Blob([before, kitBytes(name), after], { type: 'text/javascript' }));
  importScripts(url);
  URL.revokeObjectURL(url);
};
let log = [], peak = 0, strict = false;      // strict: a test's wish, no near-identical scene
const say = line => { log.push(String(line)); if (log.length > 400) log.splice(0, 200); };

// ---------------------------------------------------------------- files: a Map of path -> Uint8Array, in and out of a tool
const dirname = p => p.slice(0, p.lastIndexOf('/'));
function mkdirs(FS, dir, made) {
  if (!dir || dir === '/' || (made && made.has(dir))) return;
  if (!FS.analyzePath(dir).exists) { mkdirs(FS, dirname(dir), made); FS.mkdir(dir); }
  if (made) made.add(dir);
}
function put(FS, files) {
  const made = new Set();
  for (const [name, bytes] of files) {
    mkdirs(FS, dirname(ROOT + name), made);
    try { FS.writeFile(ROOT + name, bytes, { canOwn: true }); } catch (e) { throw new Error(`${name} could not be written (${e && e.message || e && e.errno})`); }
  }
}
function each(FS, dir, fn) {
  const at = FS.lookupPath(dir).node;
  const walk = (node, path) => {
    for (const name of Object.keys(node.contents)) {
      const child = node.contents[name];
      if (FS.isDir(child.mode)) walk(child, path + name + '/'); else fn(path + name, child);
    }
  };
  walk(at, '');
}
// The files a tool made or changed, into `files` (their bytes themselves: its file system is done with them); those it deleted, out.
function gather(FS, files) {
  const seen = new Set(), before = new Map(files);
  each(FS, ROOT.slice(0, -1), (name, node) => {
    seen.add(name);
    const had = before.get(name);
    if (had && node.contents === had && node.usedBytes === had.length) return;
    files.set(name, node.contents instanceof Uint8Array ? node.contents.subarray(0, node.usedBytes) : new Uint8Array(node.contents || 0));
  });
  for (const name of before.keys()) if (!seen.has(name)) files.delete(name);
}

// About the most memory that this step has had: its files with what runs on them.
const noted = (files, more) => { let n = more; for (const b of files.values()) n += b.length; peak = Math.max(peak, n); };
// ---------------------------------------------------------------- the converters written in C and C++
const tools = {};
function startTool(name) {
  let t = tools[name];
  if (!t) {
    kitScript(`tools/${name}.js`);
    t = tools[name] = { make: self['tool_' + name], module: new WebAssembly.Module(kitBytes(`tools/${name}.wasm`)) };
  }
  let broken = null;
  const m = {
    print: say, printErr: say, noInitialRun: true,
    instantiateWasm(imports, ok) {
      try {
        const instance = new WebAssembly.Instance(t.module, imports);
        ok(instance, t.module);
        m.memory = Object.values(instance.exports).find(x => x instanceof WebAssembly.Memory);
        return instance.exports;
      } catch (e) { broken = e; throw e; }
    },
  };
  let ready = false;
  m.onRuntimeInitialized = () => { ready = true; };
  t.make(m).catch(e => { broken ||= e; });      // it has nothing to wait for: `m` is ready when it returns
  if (!ready) throw new Error(`${name} did not start: ${broken && broken.message}`);
  return m;
}
// Runs one on `files`; what it makes or changes comes back in them. `keep`: for a script that starts it hundreds of times. The
// browser lets go of a run's memory only once the script has ended, so there each run is on the same memory, put back as it was.
function runTool(name, args, files, { cwd = '/w', dirs = [], keep = false } = {}) {
  const t = tools[name];
  let m = keep && t && t.kept;
  if (m) {
    const now = new Uint8Array(m.memory.buffer);
    now.set(m.before); now.fill(0, m.before.length);
  } else {
    m = startTool(name);
    if (keep) { tools[name].kept = m; m.before = new Uint8Array(m.memory.buffer).slice(); }
  }
  let code, done = false;
  try {
    put(m.FS, files);
    for (const d of [cwd, ...dirs]) mkdirs(m.FS, d);
    m.FS.chdir(cwd);
    try { code = m.callMain(args); } catch (e) {
      if (e && typeof e.status === 'number') code = e.status; else throw new Error(`${name}: ${e && e.message || e}: ${log.slice(-6).join(' / ')}`);
    }
    if (code) throw new Error(`${name} stopped (${code}): ${log.slice(-6).join(' / ')}`);
    gather(m.FS, files);
    noted(files, m.memory.buffer.byteLength + (py ? py._module.HEAPU8.length : 0));
    done = true;
  } finally { if (keep && !done) tools[name].kept = null; }
  if (keep) {
    m.FS.chdir('/'); empty(m.FS, ROOT.slice(0, -1));
    if (m.memory.buffer.byteLength > 96 << 20) tools[name].kept = null;      // a song's: too much to hold on to
  }
}
function empty(FS, dir) {
  for (const n of FS.readdir(dir)) {
    if (n === '.' || n === '..') continue;
    const p = dir + '/' + n;
    if (FS.isDir(FS.stat(p).mode)) { empty(FS, p); FS.rmdir(p); } else FS.unlink(p);
  }
}
// The folders a command writes into (the tools do not all make them).
function outFolders(args) {
  return args.filter(a => a.startsWith('build/')).map((a, i, all) => {
    const flag = args[args.indexOf(a) - 1], last = a.slice(a.lastIndexOf('/') + 1);
    return ROOT + (flag === '--dump-2d' || flag === '--dump-frames' || (args[2] === '--seconds' || args[2] === '--effects') && !last.includes('.') ? a : dirname(a));
  });
}

// ---------------------------------------------------------------- the converters written in Python
let py = null;
async function python() {
  if (py) return py;
  kitScript('py/pyodide.asm.js');
  kitScript('py/pyodide.js');
  const own = { 'python_stdlib.zip': 'application/zip', 'pyodide.asm.wasm': 'application/wasm' };
  self.fetch = async url => {
    const name = String(url && url.url || url).split('/').pop();
    if (!own[name]) throw new Error('no network: ' + name);
    return new Response(kitBytes('py/' + name), { headers: { 'Content-Type': own[name] } });
  };
  const p = await self.loadPyodide({
    indexURL: 'https://builder.invalid/', lockFileContents: td.decode(kitBytes('py/lock.json')),
    createPyodideModule: self._createPyodideModule, stdout: say, stderr: say, env: { HOME: '/home/pyodide' },
  });
  const site = p.runPython('import site; site.getsitepackages()[0]');
  for (const w of ['numpy', 'pillow']) p.unpackArchive(kitBytes(`py/${w}.zip`), 'zip', { extractDir: site });
  p.registerJsModule('builder_host', {
    // A converter that a script starts: its files are Python's, and `out` is where it writes.
    tool(name, args, cwd, out) {
      const files = new Map();
      for (const a of args) {
        const full = a.startsWith('/') ? a : cwd + '/' + a, at = p.FS.analyzePath(full);
        if (at.exists && !p.FS.isDir(at.object.mode)) files.set(full.slice(ROOT.length), at.object.contents.subarray(0, at.object.usedBytes));
      }
      const had = new Map(files);
      runTool(name, args, files, { cwd, dirs: [out], keep: true });
      for (const [n, bytes] of files) if (had.get(n) !== bytes) p.FS.writeFile(ROOT + n, bytes);
    },
    order(course, key) {
      const names = Object.keys(kit).filter(n => n.startsWith(`orders/${course}-`)), exact = names.find(n => n.includes(key));
      return names.length && (exact || !strict) ? { exact: !!exact, bytes: kitBytes(exact || names[0]) } : undefined;      // (None in Python; null is not)
    },
  });
  p.runPython(td.decode(kitBytes('shim.py')));
  return py = p;
}
async function runScript(args, files) {
  const p = await python();
  put(p.FS, files);
  for (const d of outFolders(args)) mkdirs(p.FS, d);
  const run = p.globals.get('run_script'), a = p.toPy(args);
  try { run(a); } catch (e) {
    if (strict) gather(p.FS, files);
    throw new Error(`${args[0]}: ${String(e.message || e).trim().split('\n').slice(-6).join(' / ')}`);
  } finally { a.destroy(); run.destroy(); }
  gather(p.FS, files);
  noted(files, p._module.HEAPU8.length);
  p.runPython('clean()');
}

// ---------------------------------------------------------------- one step
// Steps' files go from worker to worker as plain memory, packed: a Blob's memory is let go when the browser likes to, and in
// a private window there are only 2 GB of it.
async function pack(parts) {
  const stream = new CompressionStream('gzip'), out = new Response(stream.readable).arrayBuffer(), to = stream.writable.getWriter();
  out.catch(() => {});
  while (parts.length) {                 // each let go once it is in
    const bytes = parts.shift();
    for (let i = 0; i < bytes.length; i += 1 << 20) await to.write(bytes.subarray(i, i + (1 << 20)));
  }
  await to.close();
  return out;
}
// The files of `names` out of a pack, into `files`; the rest of it is passed over, never held.
async function unpack(data, names, files) {
  const stream = new DecompressionStream('gzip'), from = stream.readable.getReader(), to = stream.writable.getWriter(), all = new Uint8Array(data);
  const fed = (async () => { for (let i = 0; i < all.length; i += 1 << 20) await to.write(all.subarray(i, i + (1 << 20))); await to.close(); })();
  fed.catch(() => {});
  const want = [...names].sort((a, b) => a[1] - b[1]), room = new Uint8Array(want.reduce((n, x) => n + x[2], 0));
  let used = 0, pos = 0, k = 0;
  const target = want.map(([name, at, size]) => { const bytes = room.subarray(used, used += size); files.set(name, bytes); return { at, size, bytes }; });
  for (let r; !(r = await from.read()).done; pos += r.value.length)
    for (; k < target.length; ++k) {
      const { at, size, bytes } = target[k], start = Math.max(at, pos), end = Math.min(at + size, pos + r.value.length);
      if (end > start) bytes.set(r.value.subarray(start - pos, end - pos), start - at);
      if (at + size > pos + r.value.length) break;
    }
  await fed;
  if (k < target.length) throw new Error('a step\'s files came back short');
}
const kept = new Map();       // the scripts, the same for every step: read once
async function step(s, inputs, files) {
  log = []; peak = 0;
  for (const input of inputs) {
    const { blob, data, packed, names, always } = input;
    if (packed) await unpack(data, names, files);
    else for (const [name, at, size] of names) {
      let bytes = always && kept.get(name);
      if (!bytes) {
        bytes = data ? new Uint8Array(data, at, size) : new Uint8Array(await blob.slice(at, at + size).arrayBuffer());
        if (always) kept.set(name, bytes);
      }
      files.set(name, bytes);
    }
    input.data = null;
  }
  for (const [name, args] of s.cmds.map(c => [c[0], c.slice(1)])) {
    if (name === 'write') files.set(args[0], te.encode(args[1]));
    else if (name === 'copy') {
      for (const [n, bytes] of [...files]) if (n === args[0] || n.startsWith(args[0] + '/')) files.set(args[1] + n.slice(args[0].length), bytes);
    } else if (name === 'pack') {      // the files read whole behind a loading screen, by libdragon's mkasset
      const [from, to, ...patterns] = args, like = new RegExp(`^${from}/(${patterns.map(p => p.replaceAll('.', '\\.').replaceAll('*', '[^/]*')).join('|')})$`);
      const folders = Map.groupBy([...files.keys()].filter(n => like.test(n)), dirname);
      for (const [folder, names] of folders)
        runTool('mkasset', ['-c', '1', '-w', '16', '-o', to + folder.slice(from.length), ...names], files, { dirs: [ROOT + to + folder.slice(from.length)] });
    } else if (name === 'py') await runScript(args, files);
    else runTool(name, args, files, { dirs: outFolders(args) });
  }
  const parts = [], names = [];
  let at = 0;
  for (const name of files.keys()) if (!s.out.some(o => name === o || name.startsWith(o + '/'))) files.delete(name);
  for (const [name, bytes] of files)
    if (s.out.some(o => name === o || name.startsWith(o + '/')) && !s.drop.some(d => new RegExp(d).test(name))) {
      names.push([name, at, bytes.length]);
      parts.push(bytes);
      at += bytes.length;
    }
  for (const o of s.out) if (!names.some(([n]) => n === o || n.startsWith(o + '/'))) throw new Error(`${o} was not made: ${log.slice(-6).join(' / ')}`);
  files.clear();
  // Pictures' data and recordings pack to a ninth; sound and the finished ROM hardly do.
  if (at > 1 << 20 && !names.some(([n]) => /\.(wav|wav64|z64)$/.test(n))) return { data: await pack(parts), packed: true, names };
  if (parts.length === 1 && parts[0].length === parts[0].buffer.byteLength) return { data: parts[0].buffer, packed: false, names };
  const all = new Uint8Array(at);
  for (let i = 0; parts.length; ++i) all.set(parts.shift(), names[i][1]);
  return { data: all.buffer, packed: false, names };
}

self.onmessage = async ({ data }) => {
  const files = new Map();
  try {
    if (data.kit) { kitBlob = data.kit; kit = data.index; strict = !!data.strict; return; }
    const start = performance.now();
    const made = await step(data.step, data.inputs, files);
    self.postMessage({ done: data.step.id, ...made, seconds: (performance.now() - start) / 1000, log,
      memory: py ? py._module.HEAPU8.length : 0, peak }, [made.data]);
  } catch (e) { self.postMessage({ failed: data.step && data.step.id, error: String(e && e.message || e), log,
    left: strict ? [...files].filter(([n]) => n.startsWith('build/game/filesystem/')) : undefined }); }
};
