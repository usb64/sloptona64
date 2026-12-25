// node inputs.mjs: the checks of what the visitor gives (web/inputs.js), on this machine's ROM set and disc: ROMS, the folder of the full
// daytona93.zip; SPLIT, of the split daytona93.zip and daytona.zip; DISC, of the disc's .cue and .bin files.
import fs from 'node:fs';
import path from 'node:path';
import assert from 'node:assert';
import { createRequire } from 'node:module';
const I = createRequire(import.meta.url)('../web/inputs.js');
const file = async (p, name) => new File([await fs.openAsBlob(p)], name || path.basename(p));
const no = async (what, r) => { await assert.rejects(what, e => { assert(e instanceof I.Refused, e.stack); assert.match(e.message, r); console.log('  refused:', e.message); return true; }); };
const { ROMS, SPLIT, DISC } = process.env, REPO = path.resolve(import.meta.dirname, '../..'), images = REPO + '/extern/daytona-arcade-recomp/build/rom_cache/daytona93/';
// (.7z and .rar need a browser: archives.mjs)
const none = async () => ({ why: 'unread' });
const checkRomSet = async (files, box = 'rom') => I.checkRomSet(I.sortFor(await I.contents(files, I.WANTS(false), none), box).rom);
const checkDisc = async files => I.checkDisc(I.sortFor(await I.contents(files, I.WANTS(true), none), 'disc').disc);
const own = await file(SPLIT + '/daytona93.zip'), parent = await file(SPLIT + '/daytona.zip'), merged = await file(ROMS + '/daytona93.zip');
for (const set of [[merged], [own, parent], [parent, own]]) {
  const got = I.importRomSet(await I.readRomSet((await checkRomSet(set)).found, () => {}));
  for (const [n, b] of Object.entries(got)) assert(Buffer.from(b).equals(fs.readFileSync(images + n + '.bin')), n);
  console.log('ROM set', set.map(f => f.name).join(' + '), 'gives the board\'s memories');
}
await no(checkRomSet([own]), /split/);
await no(checkRomSet([parent]), /1994/);
await no(checkRomSet([new File([new Uint8Array(100)], 'x.zip')]), /not a zip/);
await no(checkRomSet([new File([await merged.slice(0, 9e6).arrayBuffer()], 'daytona93.zip')]), /not a zip|cut/);
const bad = new Uint8Array(await merged.arrayBuffer()); bad[2000000] ^= 255;
await no(checkRomSet([new File([bad], 'daytona93.zip')]).then(s => I.readRomSet(s.found, () => {})), /damaged/);

const names = fs.readdirSync(DISC), all = await Promise.all(names.map(n => file(DISC + '/' + n))), bins = all.filter(f => f.name.endsWith('.bin')), cue = all.find(f => f.name.endsWith('.cue'));
const want = n => fs.readFileSync(`${REPO}/build/romdata/saturn/s${String(n).padStart(2, '0')}.wav`);
const same = async (d, how) => {
  for (const n of [2, 3, 6, 9, 17, 19]) assert(Buffer.from(await (await I.trackFile(d.tracks.get(n))).arrayBuffer()).equals(want(n)), `track ${n}`);
  console.log('disc from', how, '->', d.what);
};
await same(await checkDisc(all), '.cue and .bin files');
await same(await checkDisc(bins), '.bin files alone');
const one = new File(bins, 'daytona.bin');
await same(await checkDisc([one]), 'one .bin');
const iso = new File([...Array(4061).keys()].map(i => bins[0].slice(i * 2352 + 16, i * 2352 + 2064)), 'daytona.iso');
await same(await checkDisc([new File([iso, ...bins.slice(1)], 'daytona.iso')]), 'an .iso of the whole disc');
await no(checkDisc([iso]), /data only/);
await no(checkDisc([cue]), /not given/);
await no(checkDisc(all.filter(f => !f.name.includes('Track 07'))), /Track 07/);
await no(checkDisc([own]), /No disc image/);
await no(checkDisc([new File([new Uint8Array(9e6)], 'other.bin')]), /./);
const sheet = 'FILE "daytona.iso" BINARY\nTRACK 01 MODE1/2048\nINDEX 01 00:00:00\n' + bins.slice(1).map((b, i) => `FILE "t${i + 2}.wav" WAVE\nTRACK ${i + 2} AUDIO\nINDEX 01 00:00:00\n`).join('');
const wavs = bins.slice(1).map((b, i) => new File([want(i + 2)], `t${i + 2}.wav`));
await same(await checkDisc([new File([sheet], 'd.cue'), iso, ...wavs]), '.cue, .iso and .wav files');
console.log('all right');
