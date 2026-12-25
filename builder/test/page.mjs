// The whole page, as a visitor uses it: node page.mjs arcade|saturn OUT_DIR ROM.zip... [-- DISC_FILE...]
// JOBS: cores to choose. LOW=1: low-memory mode. SIMPLE=1: the Simple Builder. TIMES=1: the steps' times and memory into data/. SHOTS=1: a picture at each tenth, and what sounded when. BROWSER: chromium (default), firefox. Says how it goes; saves the ROM and the page's log in OUT_DIR.
import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import { createRequire } from 'node:module';
const { [process.env.BROWSER || 'chromium']: kind } = createRequire(import.meta.url)('playwright');
const [version, out, ...rest] = process.argv.slice(2), cut = rest.includes('--') ? rest.indexOf('--') : rest.length;
const roms = rest.slice(0, cut), disc = rest.slice(cut + 1), html = process.env.PAGE || path.resolve(import.meta.dirname, '../../build/builder/builder.html');
fs.mkdirSync(out, { recursive: true });
const browser = await kind.launch(kind.name() === 'chromium' ? { args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--autoplay-policy=user-gesture-required'] } : {}), context = await browser.newContext({ viewport: { width: 1000, height: 900 }, acceptDownloads: true }), page = await context.newPage();
page.on('console', m => console.log('console:', m.text()));
page.on('pageerror', e => console.log('error:', e.message));
let asked = 0;
context.on('request', r => { if (!/^(file|blob|data):/.test(r.url())) { ++asked; console.log('REQUEST', r.url()); } });
page.on('filechooser', () => {});
// As many cores as let JOBS steps run side by side (two thirds of them are used).
if (process.env.JOBS) await page.addInitScript(n => Object.defineProperty(navigator, 'hardwareConcurrency', { value: n }), Math.ceil(process.env.JOBS * 1.5));
// The browser's memory, all its processes.
let peak = 0, now = 0; const most = {};       // MEMORY=1: the most while each step ran, said at the end
const mine = () => { const kids = new Map(); for (const p of fs.readdirSync('/proc')) if (/^\d+$/.test(p)) try { const f = fs.readFileSync(`/proc/${p}/stat`, 'utf8').split(') ')[1].split(' '); (kids.get(+f[1]) || kids.set(+f[1], []).get(+f[1])).push(+p); } catch {}
  const all = [], go = p => { for (const k of kids.get(p) || []) { all.push(k); go(k); } }; go(process.pid); return all; };
const memory = setInterval(() => { let n = 0; for (const p of mine()) try { n += +/Pss:\s+(\d+)/.exec(fs.readFileSync(`/proc/${p}/smaps_rollup`, 'utf8'))[1]; } catch {} now = n; peak = Math.max(peak, n); }, process.env.MEMORY ? 1000 : 3000);

if (process.env.SHOTS) await page.addInitScript(() => {
  const start = AudioBufferSourceNode.prototype.start;
  AudioBufferSourceNode.prototype.start = function (...a) { console.log(`SOUND ${this.buffer.duration.toFixed(1)} s at ${document.querySelector('#percent').textContent}, ${this.context.state}`); return start.apply(this, a); };
});
await page.goto('file://' + html);
if (process.env.SIMPLE) await page.click('#simple');
await page.click('#' + version);
await page.setInputFiles('#rom', roms);
await page.waitForFunction(() => /good|bad/.test(document.querySelector('#rom-result').className), null, { timeout: 60000 });
console.log(await page.textContent('#rom-result'));
if (disc.length) {
  await page.setInputFiles('#disc', disc);
  await page.waitForFunction(() => /good|bad/.test(document.querySelector('#disc-result').className), null, { timeout: 180000 });
  console.log(await page.textContent('#disc-result'));
}
if (process.env.LOW) await page.check('#low');
else { await page.uncheck('#low'); if (process.env.JOBS) await page.selectOption('#cores', process.env.JOBS); }
await page.click('#build', { timeout: 5000 });
let shot = -2;
for (let last = 0; ;) {
  await page.waitForTimeout(process.env.MEMORY ? 500 : 2000);
  if (process.env.MEMORY) { const w = await page.textContent('#now'); most[w] = Math.max(most[w] || 0, now); }
  const s = await page.evaluate(() => ({ done: !document.querySelector('#done').hidden, failed: !document.querySelector('#failed').hidden, line: document.querySelector('#percent').textContent + ' ' + document.querySelector('#time').textContent }));
  if (process.env.SHOTS) { const tenth = +(/^(\d+)\d %/.exec(s.line)?.[1] ?? (/^\d %/.test(s.line) ? 0 : -1)); if (tenth > shot) { shot = tenth; await page.waitForTimeout(700); await page.screenshot({ path: path.join(out, `p${tenth < 0 ? 'start' : tenth}.png`) }); } }
  if (s.done || s.failed || Date.now() - last > 30000) { last = Date.now(); console.log(s.line, `(${(peak / 1048576).toFixed(1)} GB)`); }
  if (s.done || s.failed) break;
}
fs.writeFileSync(path.join(out, 'log.txt'), await page.textContent('#log'));
await page.screenshot({ path: path.join(out, 'end.png'), fullPage: true });
if (await page.isVisible('#done')) {
  const [file] = await Promise.all([page.waitForEvent('download'), page.click('#download')]), to = path.join(out, file.suggestedFilename());
  await file.saveAs(to);
  console.log(await page.textContent('#check'));
  console.log(to, fs.statSync(to).size, crypto.createHash('sha256').update(fs.readFileSync(to)).digest('hex'));
} else console.log('FAILED', await page.textContent('#failed-text'));
if (process.env.MEMORY) for (const [w, n] of Object.entries(most).sort((a, b) => b[1] - a[1]).slice(0, 25)) console.log((n / 1048576).toFixed(2), 'GB', w);
console.log(`requests: ${asked}; peak memory ${(peak / 1048576).toFixed(1)} GB`);
if (process.env.TIMES) {      // each step's seconds and memory, for the progress and for what may run side by side (page.py)
  const got = await page.evaluate(() => performance.getEntriesByType('mark').map(m => [m.name, ...m.detail]));
  for (const [file, k] of [['times', 1], ['memory', 2]]) {
    const f = path.resolve(import.meta.dirname, `../data/${file}.json`), ids = new Set(JSON.parse(fs.readFileSync(path.resolve(import.meta.dirname, '../../build/builder/steps.json'))).map(s => s.id));
    const all = Object.entries({ ...JSON.parse(fs.readFileSync(f)), ...Object.fromEntries(got.map(g => [g[0], +g[k].toFixed(k === 1 ? 1 : 0)])) }).filter(([id]) => ids.has(id));
    fs.writeFileSync(f, JSON.stringify(Object.fromEntries(all), null, 1) + '\n');
  }
}
clearInterval(memory);
await browser.close();
