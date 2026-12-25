// What the visitor gives: archives opened, the ROM set checked, the Saturn disc's music found. Nothing here changes a file, and a name
// in an archive is only ever compared and shown: nothing is stored under it.
'use strict';
const SECTOR = 2352;
// For the message to the visitor: no control characters, nor those that turn or hide text, whatever a file is called.
const plain = s => String(s).replace(/[\u0000-\u001f\u007f-\u009f\u00ad\u200b-\u200f\u2028-\u202e\u2060-\u206f\ufeff]/g, '');
const brief = s => (s = plain(s), s.length > 80 ? `${s.slice(0, 40)}…${s.slice(-39)}` : s);
// `more`: right as far as it goes, but something has to be added to it.
class Refused extends Error { constructor(message, more = false) { super(plain(message).slice(0, 700)); this.more = more; } }

const CRC = (() => { const t = new Uint32Array(256); for (let i = 0; i < 256; ++i) { let c = i; for (let k = 0; k < 8; ++k) c = c & 1 ? c >>> 1 ^ 0xEDB88320 : c >>> 1; t[i] = c; } return t; })();
function crc32(bytes) { let c = -1; for (let i = 0; i < bytes.length; ++i) c = CRC[(c ^ bytes[i]) & 255] ^ c >>> 8; return ~c >>> 0; }
const bytesOf = async blob => new Uint8Array(await blob.arrayBuffer());
const base = name => brief(name.replaceAll('\\', '/').split('/').pop());

// ---------------------------------------------------------------- archives
// However an archive is made, no more than this is opened: so many files, archives in archives so deep, and (`room`, by what is asked for)
// so many bytes unpacked in all.
const MOST_FILES = 5000, LAYERS = 5, GB = 1 << 30;
const ARCHIVE = /\.(zip|7z|rar)$/i, PART = /\.(7z|zip|rar)\.\d+$|\.part\d+\.rar$|\.[rz]\d\d$/i;
const tooMuch = name => new Refused(`${name} holds far more than this page needs, or claims to. Give only the files it asks for.`);
const damaged = (name, from) => new Refused(name === from ? `${name} is damaged, or cut short.` : `${name} in ${from} is damaged.`);

async function kindOf(blob) {
  const b = await bytesOf(blob.slice(0, 8)), is = (...x) => x.every((v, i) => b[i] === v);
  return is(0x50, 0x4B, 3, 4) || is(0x50, 0x4B, 5, 6) ? 'zip' : is(0x37, 0x7A, 0xBC, 0xAF, 0x27, 0x1C) ? '7z' : is(0x52, 0x61, 0x72, 0x21, 0x1A, 7) ? 'rar' : null;
}
// A stream of exactly `size` bytes, or it fails: what an archive says of a file's size is not taken on trust.
const exactly = (stream, size) => {
  let n = 0;
  return stream.pipeThrough(new TransformStream({
    transform(part, to) { if ((n += part.length) > size) to.error(new Error('longer than it said')); else to.enqueue(part); },
    flush(to) { if (n !== size) to.error(new Error('shorter than it said')); },
  }));
};

// A zip's files: { name, size, crc, open() -> Blob, stream() }; null where it is packed in a way that browsers cannot read.
async function zipEntries(file, called) {
  const tail = await bytesOf(file.slice(Math.max(0, file.size - 66000))), v = new DataView(tail.buffer);
  let e = tail.length - 22;
  while (e >= 0 && v.getUint32(e, true) !== 0x06054b50) --e;
  if (e < 0) throw new Refused(`${called} is not a zip file that can be read (or it was cut short while copying).`);
  const count = v.getUint16(e + 10, true), size = v.getUint32(e + 12, true), at = v.getUint32(e + 16, true);
  if (at === 0xFFFFFFFF || count === 0xFFFF) return null;
  if (at + size > file.size) throw new Refused(`${called} is cut short.`);
  if (count > MOST_FILES || size > 16 << 20) throw tooMuch(called);
  const dir = await bytesOf(file.slice(at, at + size)), d = new DataView(dir.buffer), out = [];
  for (let i = 0, p = 0; i < count; ++i) {
    if (p + 46 > dir.length || d.getUint32(p, true) !== 0x02014b50) throw new Refused(`${called}: its list of files is damaged.`);
    const flags = d.getUint16(p + 8, true), method = d.getUint16(p + 10, true), packed = d.getUint32(p + 20, true), n = d.getUint16(p + 28, true), local = d.getUint32(p + 42, true);
    const name = new TextDecoder(flags & 0x800 ? 'utf-8' : 'latin1').decode(dir.subarray(p + 46, p + 46 + n));
    const entry = { name, size: d.getUint32(p + 24, true), crc: d.getUint32(p + 16, true), from: called };
    p += 46 + n + d.getUint16(p + 30, true) + d.getUint16(p + 32, true);
    if (name.endsWith('/')) continue;
    if (flags & 1) throw new Refused(`${called} is locked with a password.`);
    if (method !== 0 && method !== 8) return null;
    const body = async () => {
      const h = await file.slice(local, local + 30).arrayBuffer(), l = new DataView(h);
      if (h.byteLength < 30 || l.getUint32(0, true) !== 0x04034b50) throw damaged(base(name), called);
      const start = local + 30 + l.getUint16(26, true) + l.getUint16(28, true);
      return file.slice(start, start + packed);
    };
    entry.open = async () => {
      const b = await body();
      if (!method && b.size !== entry.size) throw damaged(base(name), called);
      if (!method) return b;
      try { return await new Response(exactly(b.stream().pipeThrough(new DecompressionStream('deflate-raw')), entry.size)).blob(); } catch { throw damaged(base(name), called); }
    };
    if (method) entry.stream = async () => exactly((await body()).stream().pipeThrough(new DecompressionStream('deflate-raw')), entry.size);
    out.push(entry);
  }
  return out;
}

// Everything in what was given, archives in archives too: { name, size, crc or null, from, given, open, stream? }, `given` the file it came in. `wants`: the files to unpack
// from archives that are read in one go, { sizes, names (a pattern), room }. unpack(blob, wants) opens those (app.js).
async function contents(files, wants, unpack, tell = () => {}) {
  if (files.length > MOST_FILES) throw new Refused('Too many files. Choose only the ones this page asks for.');
  const out = [], names = `${ARCHIVE.source}|${wants.names}`, wanted = new RegExp(names, 'i');
  let room = wants.room, most = MOST_FILES, top = null;
  const add = e => { if (--most < 0) throw tooMuch(e.from); e.given = top; out.push(e); };
  const into = async (blob, called, layer) => {
    const kind = await kindOf(blob);
    if (!kind) throw new Refused(PART.test(called) || !blob.size ? `${called} cannot be read.` : `${called} is not a zip, 7z or rar file that can be read (or it was cut short while copying).`);
    if (layer > LAYERS) throw new Refused(`${called}: archives in archives, more than ${LAYERS} deep. Unpack it and give the files inside.`);
    let list = kind === 'zip' ? await zipEntries(blob, called) : null;
    if (!list) {
      const got = await unpack(blob, { sizes: wants.sizes, names, room, most }, part => tell(`Unpacking ${called}: ${Math.round(100 * Math.min(1, part))} %`));
      if (got.why) throw { locked: new Refused(`${called} is locked with a password.`), large: tooMuch(called), many: tooMuch(called),
        memory: new Refused(`${called} needs more memory to unpack than this page may use. Unpack it and give the files inside.`),
        slow: new Refused(`${called} took too long to unpack. Unpack it and give the files inside.`),
        unread: new Refused(`${called} is packed in a way that this page cannot read. Unpack it and give the files inside.`) }[got.why] || damaged(called, called);
      list = got.files.map(f => ({ name: f.name, size: f.size, crc: null, from: called, open: async () => { if (!f.blob) throw damaged(base(f.name), called); return f.blob; } }));
      room -= got.files.reduce((n, f) => n + f.size, 0);
    }
    for (const e of list) {
      if (e.stream && (wanted.test(e.name) || wants.sizes.includes(e.size)) && (room -= e.size) < 0) throw tooMuch(called);
      if (!ARCHIVE.test(e.name)) { add(e); continue; }
      if (--most < 0) throw tooMuch(called);
      await into(await e.open(), base(e.name), layer + 1);
    }
  };
  for (const f of files) {
    const called = base(f.name);
    top = f;
    if (PART.test(f.name)) throw new Refused(`${called} is one part of an archive in several. Unpack it and give the files inside.`);
    if (ARCHIVE.test(f.name) || await kindOf(f)) await into(f, called, 1);
    else add({ name: f.name, size: f.size, crc: null, from: called, open: async () => f });
  }
  return out;
}

// What to look for, and which of the two each file given is for: { rom: [...], disc: [...] }, in whichever box it was put. A file that is
// plainly neither stays with its box.
const WANTS = saturn => ({ sizes: [...new Set(ROMS.map(r => r[2]))], names: saturn ? '\\.(cue|bin|iso|img|wav)$' : '(?!)', room: saturn ? 3 * GB : GB });
function sortFor(entries, box) {
  const to = { rom: [], disc: [] }, sizes = WANTS(true).sizes;
  for (const own of Map.groupBy(entries, e => e.given).values()) {
    const rom = own.some(e => sizes.includes(e.size)), disc = own.some(e => /\.(cue|bin|iso|img|wav|chd|ecm|ccd|mds|mdf|nrg|cdi)$/i.test(e.name) && !sizes.includes(e.size));
    if (rom || !disc && box === 'rom') to.rom.push(...own);
    if (disc || !rom && box === 'disc') to.disc.push(...own);
  }
  return to;
}

// ---------------------------------------------------------------- the ROM set
// Each file: name, CRC-32, size, the region it goes in and where (32-bit regions: every other 16-bit word).
const R32 = 1, SWAP = 2, WHOLE = 0;
const ROMS = [
  ['epr-16530a.12', 0x39E962B5, 0x20000, 'program', 0, R32], ['epr-16531a.13', 0x693126EB, 0x20000, 'program', 2, R32],
  ['mpr-16526.8', 0x5273B8B5, 0x200000, 'main_data', 0x400000, R32], ['mpr-16527.9', 0xFC4CB0EF, 0x200000, 'main_data', 0x400002, R32],
  ['epr-16534a.6', 0x1BB0D72D, 0x100000, 'main_data', 0x800000, R32], ['epr-16535a.7', 0x459A8BFB, 0x100000, 'main_data', 0x800002, R32],
  ['epr-16646.ic19', 0x7BA9FD6B, 0x80000, 'polygons', 0xC00000, R32], ['epr-16645.ic23', 0x78FE0B8A, 0x80000, 'polygons', 0xC00002, R32],
  ['mpr-16517.27', 0x4705D3DD, 0x200000, 'textures', 0x800000, R32], ['mpr-16516.26', 0xA260D45D, 0x200000, 'textures', 0x800002, R32],
  ['epr-16720.7', 0x8E73CFFD, 0x20000, 'sound_program', 0, SWAP], ['epr-16721.8', 0x1BB3B7B7, 0x20000, 'sound_program', 0x20000, SWAP],
  ['mpr-16528.10', 0x9CE591F6, 0x200000, 'main_data', 0, R32], ['mpr-16529.11', 0xF7095EAF, 0x200000, 'main_data', 2, R32],
  ['mpr-16537.ic28', 0x36B7C35A, 0x200000, 'copro_data', 0, R32], ['mpr-16536.ic29', 0x6D6AFED9, 0x200000, 'copro_data', 2, R32],
  ['mpr-16523.ic16', 0x2F484D42, 0x200000, 'polygons', 0, R32], ['mpr-16518.ic20', 0xDF683BF7, 0x200000, 'polygons', 2, R32],
  ['mpr-16524.ic17', 0x34658BD7, 0x200000, 'polygons', 0x400000, R32], ['mpr-16519.ic21', 0xFACD1C81, 0x200000, 'polygons', 0x400002, R32],
  ['mpr-16525.ic18', 0xFB517521, 0x200000, 'polygons', 0x800000, R32], ['mpr-16520.ic22', 0xD66BD9BD, 0x200000, 'polygons', 0x800002, R32],
  ['mpr-16522.25', 0x55D39A57, 0x200000, 'textures', 0, R32], ['mpr-16521.24', 0xAF1934FB, 0x200000, 'textures', 2, R32],
  ['opr-14742a.45', 0x90C6B117, 0x20000, 'copro_tables', 0, R32], ['opr-14743a.46', 0xAE7F446B, 0x20000, 'copro_tables', 2, R32],
  ['mpr-16491.32', 0x89920903, 0x200000, 'pcm1', 0, WHOLE], ['mpr-16492.33', 0x459E701B, 0x200000, 'pcm1', 0x200000, WHOLE],
  ['mpr-16493.4', 0x9990DB15, 0x200000, 'pcm2', 0, WHOLE], ['mpr-16494.5', 0x600E1D6C, 0x200000, 'pcm2', 0x200000, WHOLE],
];
const REGIONS = { program: 0x200000, main_data: 0x2000000, copro_data: 0x800000, copro_tables: 0x40000, polygons: 0x1000000, textures: 0x1000000,
  sound_program: 0x40000, pcm1: 0x400000, pcm2: 0x400000 };
const OWN = 10;       // the first ten are daytona93's own; the rest it shares with its parent set, daytona

// Finds the set's files, by their contents, in what was given: { found: [entry...] } or throws what is wrong.
async function checkRomSet(entries) {
  const files = [...new Set(entries.map(e => e.given))];
  for (const e of entries) if (e.crc === null && ROMS.some(r => r[2] === e.size)) e.crc = crc32(await bytesOf(await e.open()));
  const find = ([, crc, size]) => entries.find(e => e.crc === crc && e.size === size);
  const missing = ROMS.filter(r => !find(r)), names = missing.map(r => r[0]);
  if (!missing.length) return { found: ROMS.map(find) };
  if (missing.length === ROMS.length)
    throw new Refused(`This is not the daytona93 set: none of its ${ROMS.length} files are in ${!files.length ? 'what you gave' : files.slice(0, 5).map(f => base(f.name)).join(', ')}${files.length > 5 ? ', …' : ''}.`);
  if (missing.some(r => ROMS.indexOf(r) < OWN)) {
    const wrong = missing.filter(r => entries.some(e => base(e.name).toLowerCase() === r[0]));
    if (missing.filter(r => ROMS.indexOf(r) < OWN).length === OWN)
      throw new Refused('This is the daytona set (the 1994 revision). The game is built from daytona93: add daytona93.zip.', true);
    throw new Refused(wrong.length ? `Not the right contents (damaged, or another revision): ${wrong.map(r => r[0]).join(', ')}.` : `Files missing from the set: ${names.join(', ')}.`);
  }
  if (missing.every(r => r[3] === 'sound_program'))
    throw new Refused(`This set carries another version of the sound program. Add daytona.zip (its parent set) as well: it has ${names.join(' and ')}.`, true);
  throw new Refused(`This is a "split" set: ${missing.length} of the ${ROMS.length} files are in its parent set. Add daytona.zip as well.`, true);
}

// The set's files read, their contents checked: Map of name -> bytes.
async function readRomSet(found, tell) {
  const out = new Map();
  for (const [i, e] of found.entries()) {
    const [name, crc, size] = ROMS[i], bytes = await bytesOf(await e.open());
    if (bytes.length !== size || crc32(bytes) !== crc) throw new Refused(`${name} in ${e.from} is damaged.`);
    out.set(name, bytes);
    tell(i + 1, found.length);
  }
  return out;
}

// The arcade board's memories, as its hardware sees them (upstream's src/runtime/rom_import.cpp).
function importRomSet(roms) {
  const regions = Object.fromEntries(Object.entries(REGIONS).map(([n, size]) => [n, new Uint8Array(size)]));
  for (const [name, , size, region, at, how] of ROMS) {
    const from = roms.get(name), to = regions[region];
    if (how === WHOLE) to.set(from, at);
    else if (how === SWAP) for (let i = 0; i < size; i += 2) { to[at + i] = from[i + 1]; to[at + i + 1] = from[i]; }
    else { const a = new Uint16Array(from.buffer, from.byteOffset, size / 2), b = new Uint16Array(to.buffer); for (let i = 0, p = at >> 1; i < a.length; ++i, p += 2) b[p] = a[i]; }
  }
  for (let at = 0xA00000; at < 0x1000000; at += 0x100000) regions.main_data.copyWithin(at, 0x900000, 0xA00000);
  regions.tgp_program = regions.main_data.slice(0x860020, 0x860020 + 2024 * 4);
  if (crc32(regions.tgp_program) !== 0xD6D611DD) throw new Refused('The set\'s geometry program is not where it should be.');
  return regions;
}

// ---------------------------------------------------------------- the Saturn disc
// The USA disc's tracks: each one's sectors and, of those, the pause before its music.
const USA_DISC = [[4061, 0], [688, 150], [4292, 150], [2611, 150], [2334, 150], [22352, 152], [19348, 152], [21213, 150], [21864, 150], [725, 152], [758, 152],
  [715, 152], [735, 152], [2652, 152], [2930, 152], [2873, 152], [2871, 150], [754, 150], [1886, 152], [19254, 150], [21193, 150], [21779, 150]];
const clock = sectors => `${Math.floor(sectors / 4500)}:${String(Math.floor(sectors / 75) % 60).padStart(2, '0')}`;

function readCue(text, name) {
  const tracks = []; let file = null, format = null;
  for (const long of text.replace(/^\uFEFF/, '').split(/\r?\n/)) {
    const line = long.slice(0, 1000);
    let m;
    if ((m = /^\s*FILE\s+(?:"([^"]+)"|(\S+))\s+(\S+)/i.exec(line))) { file = base(m[1] || m[2]); format = m[3].toUpperCase(); }
    else if ((m = /^\s*TRACK\s+(\d+)\s+(\S+)/i.exec(line))) tracks.push({ number: +m[1], mode: m[2].toUpperCase(), file, format, index: {} });
    else if ((m = /^\s*INDEX\s+(\d+)\s+(\d+):(\d+):(\d+)/i.exec(line)) && tracks.length) tracks.at(-1).index[+m[1]] = (+m[2] * 60 + +m[3]) * 75 + +m[4];
  }
  if (!tracks.length || tracks.length > 99 || tracks.some(t => t.index[1] === undefined || !t.file)) throw new Refused(`${name} cannot be read: it does not say where the disc image's tracks are.`);
  return tracks;
}

// The bytes from `from` to `to` of a file given; a packed one is unpacked as far as that, and nothing of it kept.
async function piece(e, from, to) {
  if (e.blob || !e.stream) return bytesOf((await (e.blob ||= e.open())).slice(from, to));
  const out = new Uint8Array(Math.max(0, Math.min(to, e.size) - from)), reader = (await e.stream()).getReader();
  try {
    for (let at = 0, r; at < from + out.length && !(r = await reader.read()).done; at += r.value.length) {
      const part = r.value.subarray(Math.max(0, from - at), Math.max(0, from + out.length - at));
      if (part.length) out.set(part, Math.max(0, at - from));
    }
  } catch { throw new Refused(`${e.name} in ${e.from} is damaged.`); }
  reader.cancel().catch(() => {});
  return out;
}

// Where the sound of a .wav file is: 44.1 kHz stereo.
async function wavSound(entry, name) {
  const v = new DataView((await piece(entry, 0, 4096)).buffer);
  const id = p => String.fromCharCode(v.getUint8(p), v.getUint8(p + 1), v.getUint8(p + 2), v.getUint8(p + 3));
  if (v.byteLength < 44 || id(0) !== 'RIFF' || id(8) !== 'WAVE') throw new Refused(`${name} is not a .wav file.`);
  let ok = false;
  for (let p = 12; p + 8 <= v.byteLength; p += 8 + v.getUint32(p + 4, true) + (v.getUint32(p + 4, true) & 1)) {
    if (id(p) === 'fmt ' && p + 24 <= v.byteLength) ok = v.getUint16(p + 10, true) === 2 && v.getUint32(p + 12, true) === 44100 && v.getUint16(p + 22, true) === 16;
    if (id(p) === 'data') {
      if (!ok) throw new Refused(`${name}: the disc image's music has to be 44.1 kHz, 16-bit, stereo.`);
      return [p + 8, Math.min(entry.size, p + 8 + v.getUint32(p + 4, true))];
    }
  }
  throw new Refused(`${name} holds no sound.`);
}

// The disc's music tracks in what was given: { tracks: Map of number -> { entry, from, to }, what }. trackFile() opens one: a zip's
// are unpacked when the build comes to them, not all held from the start.
async function checkDisc(entries) {
  const given = entries
    .map(e => ({ name: base(e.name), size: e.size, from: e.from, open: e.open, stream: e.stream })).filter(e => e.size && !/^\._/.test(e.name));
  const other = given.find(e => /\.(chd|ecm|ccd|mds|mdf|nrg|cdi)$/i.test(e.name));
  if (other && !given.some(e => /\.(cue|bin|iso|img)$/i.test(e.name))) throw new Refused(`${other.name}: this page cannot open that kind of file. Convert it to .cue with .bin files.`);
  const cached = e => e.blob ||= e.open();
  const like = r => given.filter(e => r.test(e.name)).sort((a, b) => a.name.localeCompare(b.name, 'en', { numeric: true }));
  const cue = like(/\.cue$/i)[0], images = like(/\.(bin|iso|img)$/i), tracks = new Map();
  let data = null, what;
  const music = USA_DISC.slice(1).reduce((n, [s]) => n + s, 0) * SECTOR, whole = images.find(e => [SECTOR, 2048].some(d => e.size === USA_DISC[0][0] * d + music));
  if (cue && !(whole && images.length === 1 && !like(/\.wav$/i).length)) {
    if (cue.size > 1 << 20) throw new Refused(`${cue.name} cannot be read: it is no list of tracks.`);
    const list = readCue(await (await cached(cue)).text(), cue.name);
    const lost = [...new Set(list.map(t => t.file))].filter(n => !given.some(e => e.name.toLowerCase() === n.toLowerCase()));
    if (lost.length) throw new Refused(lost.length > 6 ? `${cue.name} names ${lost.length} files that were not given with it. Add them.` : `${cue.name} names files that were not given: ${lost.join(', ')}. Add them.`, true);
    let at = 0, start = 0, last = null;        // a file's tracks one after another: a place in it depends on those before
    list.forEach((t, i) => {
      t.size = t.mode === 'AUDIO' ? SECTOR : +(t.mode.split('/')[1] || SECTOR);
      const first = t.index[0] ?? t.index[1];
      if (t.file !== last) { at = first * t.size; last = t.file; } else at += (first - start) * list[i - 1].size;
      start = first; t.begin = at; t.music = at + (t.index[1] - first) * t.size;
    });
    for (const [i, t] of list.entries()) {
      const entry = given.find(e => e.name.toLowerCase() === t.file.toLowerCase());
      if (t.mode !== 'AUDIO') { data ||= { entry, at: t.music, size: t.size }; continue; }
      if (/\.(mp3|flac|ogg|ape)$/i.test(t.file)) throw new Refused(`${t.file}: the disc image's music has to be .bin or .wav files.`);
      if (t.format === 'MOTOROLA') throw new Refused(`${t.file}: its sound is stored the other way round (MOTOROLA). Convert it to an ordinary .bin.`);
      if (!(t.number > 1 && t.number <= USA_DISC.length)) continue;
      const next = list[i + 1]?.file === t.file ? list[i + 1] : null;
      if (next) await cached(entry);        // several tracks in one file: unpacked once
      const [from, to] = t.format === 'BINARY' ? [t.music, next ? next.begin : entry.size] : await wavSound(entry, t.file);
      if (!(from >= 0 && from <= to && to <= entry.size)) throw new Refused(`${cue.name} does not fit ${t.file}: a file is cut short, or it is another image's.`);
      tracks.set(t.number, { entry, from, to });
    }
    what = cue.name;
  } else if (whole) {
    const size = whole.size === USA_DISC[0][0] * SECTOR + music ? SECTOR : 2048;
    await cached(whole);
    data = { entry: whole, at: 0, size };
    USA_DISC.reduce((at, [n, pause], i) => { if (i) tracks.set(i + 1, { entry: whole, from: at + pause * SECTOR, to: at + n * SECTOR }); return at + n * (i ? SECTOR : size); }, 0);
    what = whole.name;
  } else if (images.length === USA_DISC.length && images.every((e, i) => e.size === USA_DISC[i][0] * SECTOR || !i)) {
    data = { entry: images[0], at: 0, size: images[0].size % SECTOR ? 2048 : SECTOR };
    for (const [i, e] of images.entries()) if (i) tracks.set(i + 1, { entry: e, from: USA_DISC[i][1] * SECTOR, to: e.size });
    what = `${images.length} track files`;
  } else if (images.length === 1 && images[0].size < music)
    throw new Refused(!(await (await cached(images[0])).slice(0, 64).text()).includes('SEGA SEGASATURN') ? `${images[0].name} is not a Sega Saturn disc image.` : `${images[0].name} holds the disc's data only. CD music is not part of such an .iso, and the music is what this version needs. Use the .cue with its .bin files, or an image of the whole disc (about ${Math.round((USA_DISC[0][0] * SECTOR + music) / 1e6)} MB).`);
  else if (images.length)
    throw new Refused(images.length > 1 ? `${images.length} image files, but not the ${USA_DISC.length} tracks of the USA disc. Add the disc image's .cue file, which says where its tracks are.` : `${images[0].name} is not the USA disc in one piece. Add its .cue file, which says where its tracks are.`, true);
  else throw new Refused('No disc image in these files: give a .cue with its .bin files, an .iso or .bin of the whole disc, or a .zip, .7z or .rar of those.');

  // Is it this game's disc? Its first sector says so, and its songs must be there, as long as the USA disc's (the European one's are the
  // same recordings, two sectors longer or shorter).
  if (data) {
    const at = data.at + (data.size === SECTOR ? 16 : 0), head = new TextDecoder('latin1').decode(await piece(data.entry, at, at + 256));
    if (!head.startsWith('SEGA SEGASATURN')) throw new Refused('This is not a Sega Saturn disc image.');
    if (!/DAYTONA/i.test(head)) throw new Refused(`This is another Saturn game: ${head.slice(96, 208).trim().replace(/\s+/g, ' ')}.`);
  }
  for (let n = 2; n <= 19; ++n) {
    const [count, pause] = USA_DISC[n - 1], t = tracks.get(n), size = t ? t.to - t.from : 0, length = size / SECTOR;
    if (!t) throw new Refused(`Track ${n} of the disc image is missing.`);
    if (Math.abs(length - (count - pause)) > 150)
      throw new Refused(`Track ${n} lasts ${clock(length)}, not ${clock(count - pause)}: this is not an image of the USA or the European disc of Daytona USA (1995), or a file is cut short.`);
    const at = t.from + (size >> 2 & ~3), middle = await piece(t.entry, at, at + 2 * SECTOR * 75);
    if (middle.every(b => b === 0 || b === 255)) throw new Refused(`Track ${n} is silent: the image was made without the disc's music.`);
  }
  return { tracks, what };
}

// A track as a .wav file: its size now, the file itself when it is wanted.
const trackSize = t => 44 + (t.to - t.from & ~3);
async function trackFile({ entry, from, to }) { return wavFile((await (entry.blob || entry.open())).slice(from, to)); }
function wavFile(sound) {
  const size = sound.size & ~3, h = new DataView(new ArrayBuffer(44)), text = (p, s) => [...s].forEach((c, i) => h.setUint8(p + i, c.charCodeAt(0)));
  text(0, 'RIFF'); h.setUint32(4, 36 + size, true); text(8, 'WAVEfmt '); h.setUint32(16, 16, true); h.setUint16(20, 1, true); h.setUint16(22, 2, true);
  h.setUint32(24, 44100, true); h.setUint32(28, 176400, true); h.setUint16(32, 4, true); h.setUint16(34, 16, true); text(36, 'data'); h.setUint32(40, size, true);
  return new Blob([h.buffer, sound.slice(0, size)]);
}
if (typeof module === 'object') module.exports = { Refused, contents, WANTS, sortFor, checkRomSet, readRomSet, importRomSet, checkDisc, trackSize, trackFile, wavFile, crc32 };
