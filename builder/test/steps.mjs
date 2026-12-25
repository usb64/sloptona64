// node steps.mjs [STEP...]: the page's worker on single steps in Chromium, their inputs from run_native.py's folder and
// what they make compared with what it made. JOBS (2): workers. CHAIN=DIR: each step on what the page made before it, kept
// in DIR (as the page does it); a scene without its order is left in DIR/order for orders.py.
import http from 'node:http';
import zlib from 'node:zlib';
import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';
const { chromium } = createRequire(import.meta.url)('playwright');
const REPO = path.resolve(import.meta.dirname, '../..'), B = REPO + '/build/builder/', ROOT = process.env.ROOT, CHAIN = process.env.CHAIN;
const TIMES = REPO + '/builder/data/times.json', MEMORY = REPO + '/builder/data/memory.json';
const steps = JSON.parse(fs.readFileSync(B + 'steps.json'));
const only = process.argv.slice(2), jobs = Number(process.env.JOBS || 2);
const list = steps.filter(s => !only.length || only.includes(s.id));
const files = (p, root = ROOT) => {
  const full = path.join(root, p);
  if (!fs.existsSync(full)) return [];
  if (!fs.statSync(full).isDirectory()) return [p];
  return fs.readdirSync(full).flatMap(f => files(p + '/' + f, root));
};
const pack = (paths, root = ROOT) => {
  const names = [], parts = []; let at = 0;
  for (const p of [...new Set(paths.flatMap(p => files(p, root)))]) { const b = fs.readFileSync(path.join(root, p)); names.push([p, at, b.length]); parts.push(b); at += b.length; }
  const head = Buffer.from(JSON.stringify(names)), size = Buffer.alloc(4); size.writeUInt32LE(head.length);
  return Buffer.concat([size, head, ...parts]);
};
const server = http.createServer((q, r) => {
  const u = new URL(q.url, 'http://x');
  if (u.pathname === '/') return r.setHeader('Content-Type', 'text/html'), r.end('<!doctype html>');
  if (u.pathname === '/images') return r.end(pack(['build/rom_cache/daytona93']));
  if (u.pathname === '/in') return r.end(pack(steps.find(s => s.id === u.searchParams.get('s')).needs, CHAIN || ROOT));
  if (u.pathname === '/out') {
    const parts = []; q.on('data', d => parts.push(d)); q.on('end', () => {
      const got = Buffer.concat(parts), n = got.readUInt32LE(0), b = +u.searchParams.get('packed') ? Buffer.concat([got.subarray(0, 4 + n), zlib.gunzipSync(got.subarray(4 + n))]) : got, names = JSON.parse(b.subarray(4, 4 + n)), id = u.searchParams.get('s');
      const s = steps.find(x => x.id === id), want = new Set(s.out.flatMap(p => files(p)).filter(p => !s.drop.some(d => new RegExp(d).test(p))));
      const bad = [];
      if (u.searchParams.get('left')) {
        for (const [p, at, size] of names) { const f = path.join(CHAIN, 'order', path.basename(p)); fs.mkdirSync(path.dirname(f), { recursive: true }); fs.writeFileSync(f, b.subarray(4 + n + at, 4 + n + at + size)); }
        return r.end('[]');
      }
      if (CHAIN) for (const [p, at, size] of names) { const f = path.join(CHAIN, p); fs.mkdirSync(path.dirname(f), { recursive: true }); fs.writeFileSync(f, b.subarray(4 + n + at, 4 + n + at + size)); }
      for (const [p, at, size] of names) {
        const full = path.join(ROOT, p);
        if (!want.delete(p)) { bad.push('extra ' + p); continue; }
        if (!b.subarray(4 + n + at, 4 + n + at + size).equals(fs.readFileSync(full))) {
          bad.push('differs ' + p); fs.mkdirSync(B + 'bad/' + path.dirname(p), { recursive: true }); fs.writeFileSync(B + 'bad/' + p, b.subarray(4 + n + at, 4 + n + at + size));
        }
      }
      for (const p of want) bad.push('missing ' + p);
      r.end(JSON.stringify([names.length, bad.length, bad.slice(0, 6)]));
    }); return;
  }
  const f = { '/kit.bin': B + 'kit.bin', '/kit.json': B + 'kit.json', '/worker.js': REPO + '/builder/web/worker.js' }[u.pathname];
  if (!f) return r.writeHead(404), r.end();
  if (f.endsWith('.js')) r.setHeader('Content-Type', 'text/javascript');
  fs.createReadStream(f).pipe(r);
}).listen(0);
server.keepAliveTimeout = 0;      // (no limit: an idle connection closed as a step is sent back loses it)
const base = `http://127.0.0.1:${server.address().port}`;
const profile = fs.mkdtempSync(B + 'profile-');      // (a private window's 2 GB for Blobs are not enough for what goes back and forth here)
const browser = await chromium.launchPersistentContext(profile);
const page = await browser.newPage();
page.on('console', m => console.log(m.text()));
page.on('requestfailed', r => console.log('request failed:', r.method(), r.url(), r.failure().errorText));
page.on('crash', () => { console.log('the page crashed'); process.exit(1); });
await page.goto(base + '/');
await page.exposeFunction('tell', (t, id, took, peak) => {
  console.log(t);
  if (id) fs.writeFileSync(TIMES, JSON.stringify({ ...JSON.parse(fs.readFileSync(TIMES)), [id]: +took.toFixed(1) }, null, 1));      // the progress bar's weights
  if (id) fs.writeFileSync(MEMORY, JSON.stringify({ ...JSON.parse(fs.readFileSync(MEMORY)), [id]: peak / 1048576 }, null, 1));      // what may run side by side
});
const bad = await page.evaluate(async ({ list, jobs, chain, have }) => {
  const unpack = async url => {
    const b = await (await fetch(url)).arrayBuffer(), n = new DataView(b).getUint32(0, true);
    const names = JSON.parse(new TextDecoder().decode(new Uint8Array(b, 4, n)));
    return { data: b, names: names.map(([p, at, size]) => [p, at + 4 + n, size]) };
  };
  const kit = await (await fetch('/kit.bin')).blob(), index = await (await fetch('/kit.json')).json();
  const images = await unpack('/images');
  images.blob = new Blob([images.data]); images.data = null;
  const always = [
    { blob: kit, always: true, names: Object.entries(index).filter(([n]) => n.startsWith('files/')).map(([n, [at, size]]) => [n.slice(6), at, size]) }];
  let bad = 0;
  const done = new Set(have), over = (a, b) => a === b || a.startsWith(b + '/') || b.startsWith(a + '/'), all = [...list];
  const can = s => !chain || all.every(o => o === s || done.has(o.id) || !o.out.some(p => s.needs.some(n => over(p, n))));
  let busy = 0; const stuck = () => !busy && !list.some(can);
  const work = async () => {
    let w = null;
    while (list.length) {
      const i = list.findIndex(can);
      if (i < 0) { await new Promise(ok => setTimeout(ok, 200)); if (stuck()) return; continue; }
      const [s] = list.splice(i, 1);
      ++busy;
      if (!w) { w = new Worker('/worker.js'); w.postMessage({ kit, index, strict: true }); }
      const inputs = [...always, ...(s.cmds.some(c => c.some(a => a.includes('build/rom_cache'))) ? [images] : []), await unpack('/in?s=' + s.id)];
      const m = await new Promise(ok => { w.onmessage = e => ok(e.data); w.onerror = e => ok({ error: e.message, log: [] }); w.postMessage({ step: s, inputs }); });
      if (m.error) { ++bad; await tell(`FAILED ${s.id}: ${m.error}\n   ${m.log.slice(-12).join('\n   ')}`); w.terminate(); w = null; --busy;
        if (chain && m.left?.length) { let at = 0; const names = m.left.map(([n, b]) => [n, (at += b.length) - b.length, b.length]), head = new TextEncoder().encode(JSON.stringify(names)); await fetch(`/out?left=1&s=${s.id}`, { method: 'POST', body: new Blob([new Uint32Array([head.length]), head, ...m.left.map(x => x[1])]) }); }
        continue; }
      const head = new TextEncoder().encode(JSON.stringify(m.names));
      const r = await (await fetch(`/out?s=${s.id}&packed=${+m.packed}`, { method: 'POST', body: new Blob([new Uint32Array([head.length]), head, m.data]) })).json();
      if (r[1]) ++bad;
      await tell(`${s.id} ${m.seconds.toFixed(1)} s, ${r[0]} files, ${r[1] ? r[1] + ' WRONG: ' + r[2].join(', ') : 'same'} (${Math.round(m.peak / 1048576)} MB)`, s.id, m.seconds, Math.round(m.peak / 1048576) * 1048576);
      done.add(s.id); --busy;
      if (m.memory > 700 << 20) { w.terminate(); w = null; }
    }
  };
  await Promise.all(Array.from({ length: jobs }, work));
  return bad;
}, { list, jobs, chain: !!CHAIN, have: CHAIN ? steps.filter(s => !list.includes(s)).map(s => s.id) : [] });
console.log(bad ? `${bad} steps wrong` : 'all the same');
await browser.close();
fs.rmSync(profile, { recursive: true });
server.close();
process.exit(bad ? 1 : 0);
