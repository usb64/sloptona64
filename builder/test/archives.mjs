// node archives.mjs: the page and archives of every kind, as a visitor gives them: .7z, .rar and .zip, archives in archives, both files in
// either box and order, and archives made to do harm. ROMS, SPLIT, DISC: README.md. Needs 7z; rar if it is there. MORE: a folder of more
// archives, none of them the right one (libarchive's own tests, say): each has to end in a plain refusal.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import zlib from 'node:zlib';
import assert from 'node:assert';
import { execFileSync, spawnSync } from 'node:child_process';
import { createRequire } from 'node:module';
const { [process.env.BROWSER || 'chromium']: kind } = createRequire(import.meta.url)('playwright');
const { ROMS, SPLIT, DISC, MORE } = process.env, html = process.env.PAGE || path.resolve(import.meta.dirname, '../../build/builder/builder.html');
const dir = fs.mkdtempSync(path.join(process.env.TMPDIR || os.tmpdir(), 'archives-')), at = n => path.join(dir, n);
process.on('exit', () => fs.rmSync(dir, { recursive: true, force: true }));
const run = (cmd, ...a) => execFileSync(cmd, a, { cwd: dir, stdio: ['ignore', 'ignore', 'inherit'] }), rar = !spawnSync('rar').error;
const full = path.resolve(ROMS, 'daytona93.zip');

// ---------------------------------------------------------------- made here
// A zip of [name, data, { size, crc: what it says, method, flags }].
function zip(files) {
  const parts = [], dirs = []; let pos = 0;
  for (const [name, data, o = {}] of files) {
    const n = Buffer.from(name), packed = o.packed || (o.method === 0 ? data : zlib.deflateRawSync(data)), size = o.size ?? data.length, h = Buffer.alloc(30), d = Buffer.alloc(46);
    h.writeUInt32LE(0x04034b50, 0); h.writeUInt16LE(o.flags || 0x800, 6); h.writeUInt16LE(o.method ?? 8, 8); h.writeUInt32LE(o.crc ?? zlib.crc32(data), 14); h.writeUInt32LE(packed.length, 18); h.writeUInt32LE(size, 22); h.writeUInt16LE(n.length, 26);
    d.writeUInt32LE(0x02014b50, 0); h.copy(d, 8, 6, 26); d.writeUInt16LE(n.length, 28); d.writeUInt32LE(o.at ?? pos, 42);
    parts.push(h, n, packed); pos += 30 + n.length + packed.length; dirs.push(d, n);
  }
  const all = Buffer.concat(dirs), e = Buffer.alloc(22);
  e.writeUInt32LE(0x06054b50, 0); e.writeUInt16LE(files.length, 8); e.writeUInt16LE(files.length, 10); e.writeUInt32LE(all.length, 12); e.writeUInt32LE(pos, 16);
  return Buffer.concat([...parts, all, e]);
}
const put = (name, data) => { fs.writeFileSync(at(name), data); return at(name); };
const flip = (from, name, where) => { const b = fs.readFileSync(from); for (const w of where) b[Math.floor(w * b.length)] ^= 0x5a; return put(name, b); };
fs.mkdirSync(at('set'));
execFileSync('python3', ['-I', '-c', 'import sys, zipfile, os\nz = zipfile.ZipFile(sys.argv[1])\nfor i in z.infolist(): open(os.path.join(sys.argv[2], os.path.basename(i.filename)), "wb").write(z.read(i))', full, at('set')]);
const roms = fs.readdirSync(at('set'));
run('7z', 'a', '-mx=1', 'set.7z', 'set/');
fs.copyFileSync(full, at('daytona93.zip'));
run('7z', 'a', '-mx=0', 'layer2.7z', 'daytona93.zip');
run('7z', 'a', '-mx=0', '-tzip', 'layer3.zip', 'layer2.7z');
run('7z', 'a', '-mx=0', 'layer4.7z', 'layer3.zip'); run('7z', 'a', '-mx=0', '-tzip', 'layer5.zip', 'layer4.7z'); run('7z', 'a', '-mx=0', 'layer6.7z', 'layer5.zip');
run('7z', 'a', '-p1', 'locked.7z', 'set/epr-16530a.12'); run('7z', 'a', '-p1', '-mhe=on', 'locked-names.7z', 'set/epr-16530a.12');
if (rar) {
  run('rar', 'a', '-r', '-m1', '-idq', 'set.rar', 'set/'); run('rar', 'a', '-r', '-m1', '-s', '-idq', 'solid.rar', 'set/');
  run('rar', 'a', '-r', '-m0', '-v20m', '-idq', 'parts.rar', 'set/'); run('rar', 'a', '-hp1', '-idq', 'locked.rar', 'set/epr-16530a.12'); run('rar', 'a', '-p1', '-idq', 'locked2.rar', 'set/epr-16530a.12');
}
const zeros = Buffer.alloc(1 << 28), big = zlib.deflateRawSync(zeros), names = roms.map(n => [`../../../${n}`, fs.readFileSync(at('set/' + n)), { method: 0 }]);
// Four files of 2 GB of nothing, 1.3 MB packed; unwanted names, so that they only have to be passed over; and one with a wanted size.
for (let i = 0; i < 4; ++i) { const f = fs.openSync(at(`zero${i}`), 'w'); fs.ftruncateSync(f, 2 ** 31); fs.closeSync(f); }
run('7z', 'a', '-mx=1', '-m0=lzma2:d=16m', 'zeros.7z', 'zero0', 'zero1', 'zero2', 'zero3');
if (rar) run('rar', 'a', '-m1', '-idq', 'zeros.rar', 'zero0');
let deep = zip([['x.bin', Buffer.from('nothing')]]); for (let i = 0; i < 40; ++i) deep = zip([[`${i}.zip`, deep]]);

// ---------------------------------------------------------------- given
const good = /The right set/, others = /not the daytona93 set/, much = /far more than this page needs/, broken = /damaged|cut short|cannot be read|cannot read/;
const cases = [
  ['a .7z', [at('set.7z')], good], ['a .zip in a .7z', [at('layer2.7z')], good], ['five layers, .zip and .7z', [at('layer5.zip')], good], ['six layers', [at('layer6.7z')], /more than 5 deep/],
  ['a .7z called .zip', [put('called.zip', fs.readFileSync(at('set.7z')))], good], ['the set\'s files, loose', roms.map(n => at('set/' + n)), good],
  ['names that climb out of the folder', [put('climb.zip', zip(names))], good],
  ['locked .7z', [at('locked.7z')], /password/], ['locked .7z, its names too', [at('locked-names.7z')], /password/], ['8 GB of nothing in a .7z', [at('zeros.7z')], much],
  ['a .7z cut short', [put('short.7z', fs.readFileSync(at('set.7z')).subarray(0, 9e6))], broken], ['a .7z with wrong bytes', [flip(at('set.7z'), 'wrong.7z', [.3, .6])], broken],
  ['a .7z with a wrong list', [flip(at('layer2.7z'), 'list.7z', [.99999])], broken],
  ['a .zip that unpacks to more than it says', [put('lies.zip', zip(names.map(([n, d, o]) => /16530a/.test(n) ? [n, zeros, { packed: big, size: d.length, crc: zlib.crc32(d) }] : [n, d, o])))], broken],
  ['a .zip in it that does', [put('lies2.zip', zip([['daytona93.zip', zeros, { packed: big, size: 5000 }]]))], broken],
  ['a .zip that says 4 GB', [put('claims.zip', zip([['daytona93.zip', zeros, { packed: big, size: 0xFFFFFFFE }]]))], much],
  ['forty layers', [put('deep.zip', deep)], /more than 5 deep/], ['60,000 files', [put('many.zip', zip(Array.from({ length: 60000 }, (_, i) => [`${i}`, Buffer.alloc(0)])))], much],
  ['3,000 times the same place', [put('same.zip', zip(Array.from({ length: 3000 }, (_, i) => [`${i}.zip`, i ? Buffer.alloc(0) : zeros, { packed: i ? Buffer.alloc(0) : big, size: 1 << 28, at: 0 }])))], new RegExp(`${much.source}|${broken.source}`)],
  ['a .zip whose files lie outside it', [put('outside.zip', zip([['daytona93.zip', Buffer.from('x'), { at: 0xFFFFFF00 }]]))], broken],
  ['a name with HTML and hidden characters', [{ name: '<img src=x onerror=document.title=1>\u202egnp.zip', mimeType: 'application/zip', buffer: zip([['a', Buffer.from('a')]]) }], others], ['an empty .zip', [put('empty.zip', zip([]))], others],
  ['an empty file', [put('nothing.zip', '')], broken], ['text called .rar', [put('text.rar', 'no archive')], broken], ['a part', [put('set.7z.001', 'x')], /one part/],
  ...rar ? [['a .rar', [at('set.rar')], good], ['a solid .rar', [at('solid.rar')], good], ['one part of a .rar', [at('parts.part1.rar')], /one part/], ['locked .rar, its names too', [at('locked.rar')], /password/],
    ['locked .rar', [at('locked2.rar')], /password/], ['2 GB of nothing in a .rar', [at('zeros.rar')], much], ['a .rar cut short', [put('short.rar', fs.readFileSync(at('set.rar')).subarray(0, 9e6))], broken], ['a .rar with wrong bytes', [flip(at('set.rar'), 'wrong.rar', [.3, .6])], broken]] : [],
];
const only = new RegExp(process.env.ONLY || '.');      // ONLY: a pattern, the cases to run (and no more); 'orders': the last part alone
const browser = await kind.launch(), errors = [];
const open = async version => {
  const page = await browser.newPage();
  page.on('crash', () => errors.push('the page crashed'));
  page.on('pageerror', e => errors.push(e.message)); page.on('dialog', d => { errors.push('a dialog'); d.dismiss(); }); page.on('filechooser', () => {}); page.on('download', () => errors.push('a download'));
  page.on('request', r => { if (!/^(file|blob|data):/.test(r.url())) errors.push('a request: ' + r.url()); });
  await page.goto('file://' + html); await page.click('#' + version);
  return page;
};
const settled = async (page, box) => { await page.waitForFunction(b => /good|bad/.test(document.querySelector(`#${b}-result`).className), box, { timeout: 100000 }); return page.textContent(`#${box}-result`); };
const give = async (page, files, box = 'rom') => { await page.evaluate(b => { document.querySelector(`#${b}-result`).className = ''; }, box); await page.setInputFiles('#' + box, files); return settled(page, box); };
let bad = 0;
const judge = (what, text, want) => { const ok = want.test(text); if (!ok) ++bad; console.log(ok ? '  ' : 'NO', what, '->', text.slice(0, 150)); };
const some = async (list, version = 'arcade') => { const page = await open(version); for (const [what, files, want] of list) { const t = performance.now(), text = await give(page, files).catch(e => 'no answer: ' + e.message.slice(0, 60)); judge(`${what} (${((performance.now() - t) / 1000).toFixed(1)} s)`, text, want); } assert.notStrictEqual(await page.title(), '1'); await page.close(); };

const mine = process.env.ONLY === 'orders' ? [] : cases.filter(c => only.test(c[0])), half = process.env.ONLY ? 0 : mine.length >> 1;
await Promise.all([some(mine.slice(0, half)), some(mine.slice(half))]);
if (process.env.ONLY && process.env.ONLY !== 'orders') { await browser.close(); process.exit(bad ? 1 : 0); }
if (MORE) {      // each ends in words, whatever is in it
  const list = fs.readdirSync(MORE).map(n => [n, [path.join(MORE, n)], /./]), page = await open('arcade'), said = {};
  for (const [n, files] of list) { const text = await give(page, files).catch(() => 'NO ANSWER'); const k = text.replace(n, 'X').replace(/^\S+ (in|is)/, 'X $1').slice(0, 60); (said[k] ||= []).push(n); if (/NO ANSWER|right set/.test(text)) { ++bad; console.log('NO', n, text); } }
  for (const [k, l] of Object.entries(said)) console.log(`  ${l.length} of ${list.length}: ${k} (${l.slice(0, 3).join(', ')})`);
  await page.close();
}

// ---------------------------------------------------------------- both files, any order, either box
const image = fs.readdirSync(DISC).map(n => path.join(DISC, n)), split = [path.resolve(SPLIT, 'daytona93.zip'), path.resolve(SPLIT, 'daytona.zip')];
for (const [what, turns, patient] of (l => [false, true].flatMap(p => l.map(x => [...x, p])))([['the ROMs, then the disc', [['rom', [full]], ['disc', image]]], ['the disc, then the ROMs', [['disc', image], ['rom', [full]]]], ['the disc in the ROMs\' box, then the ROMs in the disc\'s', [['rom', image], ['disc', [full]]]],
  ['both at once', [['rom', [full, ...image]]]], ['the disc and half a split set, then the other half in the disc\'s box', [['disc', [...image, split[0]]], ['disc', [split[1]]]]]])) {
  const page = await open('saturn');
  for (const [box, files] of turns) { await page.setInputFiles('#' + box, files); if (patient) await page.waitForTimeout(6000); }
  const ok = await page.waitForFunction(() => !document.querySelector('#build').disabled, null, { timeout: 60000 }).then(() => true, () => false);
  if (!ok) ++bad;
  const green = await page.$$eval('.set', l => l.map(x => `${x.textContent} ${getComputedStyle(x).color}`));
  console.log(ok ? '  ' : 'NO', what + (patient ? ', slowly' : ''), '->', ok ? 'ready to build' : 'not ready', green.join(', '), ok ? '' : await page.textContent('#rom-result') + ' / ' + await page.textContent('#disc-result'));
  if (what === 'both at once') { if (process.env.SHOT) await page.screenshot({ path: process.env.SHOT, fullPage: true }); }
  await page.close();
}
await browser.close();
if (errors.length) { bad += errors.length; console.log('NO', [...new Set(errors)].join('\n')); }
console.log(bad ? `${bad} wrong` : 'all right');
process.exitCode = bad ? 1 : 0;
