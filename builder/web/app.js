// The page: takes the files, checks them, hands the recipe's steps to workers and offers the ROM.
const PAGE = /*PAGE*/{};       // page.py: { index, size, steps, expected }
const $ = id => document.getElementById(id);
const wait = ms => new Promise(ok => setTimeout(ok, ms));
let version = null, romSet = null, disc = null, build = null;

function show(el, good, text) {
  el.className = `result ${good === null ? 'soft' : good ? 'good' : 'bad'}`; el.textContent = text;
  const set = $(el.id.replace('result', 'drop')).querySelector('.set');
  set.textContent = good === null ? 'Checking' : good ? 'OK' : 'Try again';
  set.classList.toggle('ok', !!good);
}
function say(line) { $('log-part').hidden = false; $('log').textContent += line + '\n'; }

// ---------------------------------------------------------------- can this browser do it?
const lacks = [['DecompressionStream', 'DecompressionStream' in self], ['WebAssembly', 'WebAssembly' in self], ['Worker', 'Worker' in self], ['Map.groupBy', !!Map.groupBy]].filter(x => !x[1]);
if (lacks.length) {
  $('unfit').hidden = false;
  $('unfit').textContent = 'This browser is too old for the builder. Use a current Chrome, Edge or Firefox on a computer.';
  $('arcade').disabled = $('saturn').disabled = true;
}
// What this computer has: its cores, and its memory in GB as the browser tells it (rounded down; Firefox and Safari do not say). Steps run
// side by side, on two thirds of the cores at most and as far as the memory reaches: a step waits while what runs and what is held would go over the budget (MB).
const cores = navigator.hardwareConcurrency || 4, memory = navigator.deviceMemory || 0, limit = Math.max(1, Math.floor(cores * 2 / 3)), usual = Math.min(limit, 8);
const budget = memory ? (memory < 4 ? 1200 : memory < 8 ? 1700 : memory < 16 ? 4000 : 7000) : cores < 3 ? 1700 : cores < 5 ? 3000 : 4000;
$('computer').textContent = `${cores} processor core${cores > 1 ? 's' : ''}, ${memory ? `${memory < 8 ? 'about ' : ''}${memory} GB of memory${memory < 8 ? '' : ' or more'}` : 'memory unknown (this browser does not say)'}.` +
  (cores < 2 || memory && memory < 4 ? ' That is under the minimum: it may not finish.' : '');
for (let n = 1; n <= Math.min(limit, 16); ++n) $('cores').append(new Option(n, n, n === usual, n === usual));
// Low-memory mode: chosen by itself where the browser says that the computer has 4 GB or less.
$('low').onchange = () => { $('cores').disabled = $('low').checked; $('needs').textContent = $('low').checked ? '' : `The build uses up to ${(budget / 1000).toFixed(budget % 1000 ? 1 : 0)} GB of it.`; };
$('low').checked = navigator.deviceMemory <= 4;
$('low').onchange();

// ---------------------------------------------------------------- the look, plain or not, and the show (show.js)
let simple = false, muted = false, stage = null;
$('mute').onclick = () => { muted = !muted; $('mute').textContent = muted ? 'Unmute' : 'Mute'; stage?.sounds.mute(muted); };
$('simple').onclick = () => {      // plain HTML, and nothing of the show made or played; the ROM is the same
  simple = !simple;
  $('look').disabled = simple;
  document.body.classList.toggle('simple', simple);
  $('simple').textContent = simple ? 'Full Builder' : 'Simple Builder';
  if (simple) stage?.stop();
};
const CALLS = [[.3, 'eae2105', 'Seven laps to go!'], [.5, 'eae2106', 'Five laps to go!'], [.8, 'eae2107', 'Two laps to go!'], [.9, 'eae2108', 'The white flag is out!']];
class Show {
  constructor() { this.sounds = new Sounds(); this.sounds.mute(muted); this.files = new Map(); this.said = 0; $('stage').hidden = false; $('getting').hidden = false; $('big').textContent = $('call').textContent = ''; }
  // What the opening steps made (their files are the build's, or the show's alone).
  async take({ data, packed, names }) {
    const mine = names.filter(([n]) => /(show\.bin|t11\.wav|t41\.wav|\/eae\w+\.wav)$/.test(n));
    if (!mine.length) return;
    const all = packed ? await new Response(new Blob([data]).stream().pipeThrough(new DecompressionStream('gzip'))).arrayBuffer() : data;
    for (const [n, at, size] of mine) this.files.set(n.split('/').pop().split('.')[0], all.slice(at, at + size));
  }
  async start() {
    if (this.over) return;
    try { this.road = new Road($('road'), this.files.get('show')); } catch (e) { say(`(No car: ${e.message}.)`); $('stage').hidden = true; }
    for (const [name, wav] of this.files) if (name !== 'show') await this.sounds.add(name, wav).catch(e => say(`(A sound could not be played: ${e.message}.)`));
    this.files.clear();
    if (this.over) return;
    $('getting').hidden = true;
    this.call('Gentlemen, start your engines!');
    this.sounds.play('eae2100', 1, () => this.sounds.play('t11', .7));
    this.on = true;
  }
  call(text) { $('call').textContent = text; clearTimeout(this.timer); this.timer = setTimeout(() => { $('call').textContent = ''; }, 4500); }
  progress(part) {
    if (!this.on) return;
    this.road?.progress(part);
    $('big').textContent = Math.floor(part * 100);
    let last = null;
    while (this.said < CALLS.length && part >= CALLS[this.said][0]) last = CALLS[this.said++];
    if (last) { this.sounds.play(last[1]); this.call(last[2]); }
  }
  finish() { if (!this.on) return this.stop(); this.road?.finish(); $('big').textContent = ''; this.call('Finish!'); this.sounds.play('t41', .7); }
  stop() { this.over = true; this.on = false; this.road?.stop(); this.sounds.close(); clearTimeout(this.timer); $('stage').hidden = true; if (stage === this) stage = null; }
}

// ---------------------------------------------------------------- the two versions and their files
function choose(v) {
  if (build) return;
  version = v;
  for (const id of ['arcade', 'saturn']) $(id).setAttribute('aria-pressed', id === v);
  $('files').hidden = false;
  $('disc-part').hidden = v !== 'saturn';
  $('failed').hidden = true;             // (a ROM that is ready stays to be downloaded until the next build starts)
  ready();
  if (!romSet) $('rom').click();        // straight to the prompt for what is missing
  else if (v === 'saturn' && !disc) $('disc').click();
}
$('arcade').onclick = () => choose('arcade');
$('saturn').onclick = () => choose('saturn');
const ready = () => { $('build').disabled = !!build || waiting > 0 || !romSet || version === 'saturn' && !disc; };

// One .7z or .rar, opened by libarchive in a worker of its own (unpack.js), which is ended after it, or when it says nothing for a minute.
async function unpack(file, wants, tell) {
  const own = await openKit(), part = n => own.slice(PAGE.index[n][0], PAGE.index[n][0] + PAGE.index[n][1]);
  const url = URL.createObjectURL(new Blob([part('tools/unpack.js')], { type: 'text/javascript' })), w = new Worker(url);
  let quiet;
  try {
    const wasm = await part('tools/unpack.wasm').arrayBuffer();
    return await new Promise(ok => {
      const alive = () => { clearTimeout(quiet); quiet = setTimeout(() => ok({ why: 'slow' }), 60000); };
      w.onmessage = ({ data }) => { alive(); if (data.part === undefined) ok(data); else tell(data.part); };
      w.onerror = e => { e.preventDefault(); ok({ why: 'damaged' }); };
      alive();
      w.postMessage({ file, wasm, ...wants });
    });
  } finally { clearTimeout(quiet); w.terminate(); URL.revokeObjectURL(url); }
}

// Either box takes either file, or both at once, in any order (sortFor): what is meant for the other box goes there. What is given while
// files are being checked waits its turn. A file of a set that still lacks something is kept for when the rest comes.
const checks = { rom: checkRoms, disc: checkImage }, kept = { rom: [], disc: [] }, shown = { rom: null, disc: null };
let line = Promise.resolve(), waiting = 0;
function result(box, good, text) { if (good !== null) shown[box] = [good, text]; show($(`${box}-result`), good, text); }
function take(files, box) {
  if (build) return;
  if (waiting++) result(box, null, 'Waiting for the files before these…');
  ready();
  line = line.then(() => sorted(files, box)).catch(e => result(box, false, problem(e))).then(() => { --waiting; ready(); });
}
async function sorted(files, box) {
  const saturn = version === 'saturn', other = box === 'rom' ? 'disc' : 'rom';
  result(box, null, box === 'rom' ? 'Checking the set…' : 'Checking the disc image… (a large archive takes a minute)');
  let to;
  try {
    to = sortFor(await contents(files, WANTS(saturn), unpack, text => result(box, null, text)), saturn ? box : 'rom');
  } catch (e) { drop(box); return result(box, false, problem(e)); }
  if (!saturn) { to.rom.push(...to.disc.filter(e => !to.rom.includes(e))); to.disc = []; }
  if (to[other].length && !to[box].length) {          // none of it for this box: as it was
    if (shown[box]) result(box, ...shown[box]);
    else { $(`${box}-result`).textContent = ''; $(`${box}-drop`).querySelector('.set').textContent = box === 'rom' ? 'Choose file' : 'Choose files'; }
  } else await check(box, to[box]);
  if (to[other].length) await check(other, to[other]);
}
function drop(box) { if (box === 'rom') romSet = null; else disc = null; }
async function check(box, entries) {
  const all = [...kept[box].filter(g => !entries.some(e => e.given.name === g.given.name)), ...entries];
  drop(box);
  kept[box] = [];
  try {
    const [value, text] = await checks[box](all, text => result(box, null, text));
    if (box === 'rom') romSet = value; else disc = value;
    result(box, true, text);
  } catch (e) {
    if (e.more) kept[box] = all;
    result(box, false, problem(e));
  }
}
async function checkRoms(entries, tell) {
  tell('Checking the set…');
  const { found } = await checkRomSet(entries);
  const roms = await readRomSet(found, (n, of) => tell(`Checking the set's files: ${n} of ${of}`));
  // The board's memories in one Blob (once: 83 MB), which only the steps that read them open.
  const images = Object.entries(importRomSet(roms));
  let at = 0;
  return [{ names: images.map(([n, b]) => [`build/rom_cache/daytona93/${n}.bin`, (at += b.length) - b.length, b.length]), blob: new Blob(images.map(x => x[1])) },
    `The right set: all ${found.length} files have the right contents.`];
}
async function checkImage(entries, tell) {
  tell('Checking the disc image… (a large archive takes a minute)');
  const got = await checkDisc(entries);
  return [got, `The right disc image: Daytona USA for the Saturn, ${got.tracks.size} tracks of music (${got.what}).`];
}
const problem = e => e instanceof Refused ? e.message : `Could not read the files (${e && e.message || e}).`;
for (const box of ['rom', 'disc']) {
  const input = $(box), label = $(`${box}-drop`);
  input.onchange = () => { const files = [...input.files]; input.value = ''; if (files.length) take(files, box); };
  for (const e of ['dragenter', 'dragover']) label.addEventListener(e, x => { x.preventDefault(); label.classList.add('over'); });
  for (const e of ['dragleave', 'drop']) label.addEventListener(e, x => { x.preventDefault(); label.classList.remove('over'); });
  label.addEventListener('drop', e => { const files = [...e.dataTransfer.files]; if (files.length) take(files, box); });
}
for (const e of ['dragover', 'drop']) addEventListener(e, x => x.preventDefault());      // a file dropped beside the box must not replace the page

// ---------------------------------------------------------------- the page's own files
let opened = null;
const openKit = () => opened ||= readKit().catch(e => { opened = null; throw e; });
async function readKit() {
  const text = $('kit').textContent, parts = [];
  for (let i = 0; i < text.length; i += 1 << 20) {
    const s = atob(text.slice(i, i + (1 << 20))), b = new Uint8Array(s.length);
    for (let k = 0; k < s.length; ++k) b[k] = s.charCodeAt(k);
    parts.push(b);
    if (!(i >> 20 & 3)) await wait(0);
  }
  const blob = await new Response(new Blob(parts).stream().pipeThrough(new DecompressionStream('gzip'))).blob();
  if (blob.size !== PAGE.size) throw new Error('this page is damaged: get it again');
  $('kit').remove();
  return blob;
}

// ---------------------------------------------------------------- the build
const overlaps = (a, b) => a === b || a.startsWith(b + '/') || b.startsWith(a + '/');
const under = (name, need) => name === need || name.startsWith(need + '/');

class Build {
  constructor(version, jobs, low, show) {
    this.version = version; this.jobs = low ? 1 : jobs; this.low = low; this.budget = budget; this.show = show; this.started = performance.now();
    this.steps = PAGE.steps.filter(s => (!s.version || s.version === version) && (show || !s.show));
    // The show comes first: its own steps, and those of the build that it takes something from.
    this.opening = new Set(show ? this.steps.filter(s => s.show || s.out.some(o => /\/t11\.wav$/.test(o) || this.steps.some(t => t.show && t.needs.some(n => overlaps(n, o))))) : []);
    this.workers = []; this.packs = []; this.running = new Map(); this.done = new Set(); this.over = false;
    // What waits for what, and how much work hangs on each step: the longest chain goes first.
    for (const s of this.steps) s.after = this.steps.filter(o => o !== s && o.out.some(p => s.needs.some(n => overlaps(p, n))));
    const chain = s => s.chain ??= s.weight + Math.max(0, ...this.steps.filter(o => o.after.includes(s)).map(chain));
    for (const s of this.steps) { s.chain = undefined; }
    for (const s of this.steps) chain(s);
    this.total = this.steps.reduce((n, s) => n + s.weight, 0);
  }
  seconds() { return (performance.now() - this.started) / 1000; }

  async run() {
    const blob = await openKit(), named = Object.entries(PAGE.index).filter(([n]) => n.startsWith('files/')).map(([n, [at, size]]) => [n.slice(6), at, size]);
    this.kit = blob;
    this.always = [{ blob, names: named, always: true }];
    this.images = romSet;
    this.ready = named.filter(([n]) => n.startsWith('build/game/'));       // ready-made files of the game's folder
    if (this.version === 'saturn') for (const [n, t] of disc.tracks) this.packs.push({ track: t, names: [[`build/romdata/saturn/s${String(n).padStart(2, '0')}.wav`, 0, trackSize(t)]] });
    this.worker_url = URL.createObjectURL(new Blob([PAGE.worker], { type: 'text/javascript' }));
    this.timer = setInterval(() => this.draw(), 500);
    try {
      return await new Promise((ok, no) => { this.ok = ok; this.no = no; this.next(); this.draw(); });
    } finally {
      this.over = true;
      clearInterval(this.timer);
      for (const w of this.workers) w.terminate();
      URL.revokeObjectURL(this.worker_url);
    }
  }
  next() {
    if (this.over) return;
    const waiting = this.steps.filter(s => !this.done.has(s) && !this.running.has(s) && (!this.opening.size || this.opening.has(s)) && s.after.every(o => this.done.has(o)));
    // Much held between steps: first those that let the most of it go.
    const held = this.packs.reduce((n, p) => n + (p.data ? p.data.byteLength : 0), 0);
    const much = held > (this.low ? 0 : 400 << 20);
    if (much) for (const s of waiting) s.frees = this.packs.reduce((n, p) => n + (p.data && this.wanted(p, o => o !== s && !this.done.has(o)) ? 0 : p.data?.byteLength || 0), 0);
    waiting.sort((a, b) => (much ? b.frees - a.frees : 0) || b.chain - a.chain);
    for (const s of waiting) {
      if (this.running.size >= this.jobs) break;
      if (this.running.size && !this.low && this.taken(held) + s.memory > this.budget) continue;       // a smaller one may fit
      this.start(s).catch(this.no);
    }
    if (this.done.size === this.steps.length) this.ok(new Blob([this.packs.find(p => p.names[0][0].endsWith('.z64')).data]));
  }
  // About what the browser holds now, MB: itself with the page, what waits between steps, and the workers.
  taken(held) { return 500 + held / 1048576 + this.workers.reduce((n, w) => n + Math.max(w.memory || 0, w.step ? w.step.memory : 0), 0); }
  wanted(p, by) { return this.steps.some(o => by(o) && p.names.some(([n]) => o.needs.some(x => under(n, x)))); }
  async start(s) {
    let w = this.workers.find(x => !x.step);
    if (!w) {
      w = new Worker(this.worker_url);
      w.postMessage({ kit: this.kit, index: PAGE.index });
      this.workers.push(w);
    }
    w.step = s;
    this.running.set(s, performance.now());
    w.onmessage = e => this.finished(w, s, e.data);
    w.onerror = e => { e.preventDefault(); this.finished(w, s, { error: e.message || 'it ran out of memory', log: [] }); };
    const inputs = this.packs.map(p => ({ track: p.track, data: p.data, packed: p.packed, names: p.names.filter(([n]) => s.needs.some(x => under(n, x))) })).filter(p => p.names.length);
    try {
      for (const p of inputs) if (p.track) { p.blob = await trackFile(p.track); delete p.track; }
    } catch (e) { return this.finished(w, s, { error: e.message || String(e), log: [] }); }
    if (this.over) return;
    w.postMessage({ step: { id: s.id, cmds: s.cmds, out: s.out, drop: s.drop }, inputs: [...this.always, ...(s.cmds.some(c => c.some(a => a.includes('build/rom_cache'))) ? [this.images] : []), ...inputs] });
  }
  finished(w, s, m) {
    if (this.over) return;
    const drop = () => { w.terminate(); this.workers.splice(this.workers.indexOf(w), 1); };
    if (m.error) {
      drop();
      this.running.delete(s);
      // Memory is what a browser runs out of: once more, with fewer steps side by side and less held.
      if (/memory|allocation|too big|RangeError|Array buffer/i.test(m.error) && !s.again) {
        s.again = this.low = true; this.jobs = Math.max(1, this.jobs >> 1); this.budget = this.budget * .6;
        say(`${s.say}: not enough memory (${m.error}). Trying again with ${this.jobs} at a time.`);
        return this.next();
      }
      if (s.show) {        // the ROM does not need it
        say(`(${s.say}: ${m.error}. The build goes on without it.)`);
        for (const o of this.steps.filter(o => o.show)) this.dropped(o);
        this.show?.stop(); this.show = null;
        return this.next();
      }
      say(`FAILED ${s.id}: ${m.error}\n${(m.log || []).slice(-15).join('\n')}`);
      return this.no(new Error(`${s.say}: ${m.error}`));
    }
    w.step = null;
    w.memory = m.memory / 1048576;
    if (w.memory > (this.low ? 100 : Math.min(700, this.budget / 6))) drop();      // (its memory does not shrink again: a fresh one takes its place)
    this.running.delete(s);
    this.done.add(s);
    s.took = m.seconds;
    performance.mark(s.id, { detail: [m.seconds, m.peak / 1048576] });        // (test/page.mjs reads them)
    say(`${clock(this.seconds() * 75).padStart(5)}  ${s.say} (${m.seconds.toFixed(1)} s)${m.log.some(l => /near-identical/.test(l)) ? ' [a near-identical scene]' : ''}`);
    if (this.opening.has(s)) {
      this.opening.delete(s);
      const show = this.show;
      show?.take(m).then(() => { if (!this.opening.size && !this.over) return show.start(); }).catch(e => say(`(The show: ${e.message}.)`));
    }
    this.packs.push({ data: m.data, packed: m.packed, names: m.names });
    // What no step to come needs is let go.
    this.packs = this.packs.filter(p => p.names[0][0].endsWith('.z64') || this.wanted(p, o => !this.done.has(o)));
    this.next();         // (the work before its picture: nothing in that can hold it up)
    this.draw();
  }
  dropped(s) { this.opening.delete(s); this.running.delete(s); this.steps = this.steps.filter(o => o !== s); this.total = this.steps.reduce((n, o) => n + o.weight, 0); }
  draw() {
    if (this.over) return;
    if (this.opening.size) { $('bar').value = 0; $('percent').textContent = 'Initializing Builder'; $('time').textContent = clock(this.seconds() * 75); this.list(); return; }
    const now = performance.now();
    let work = [...this.done].reduce((n, s) => n + s.weight, 0);
    const pace = (() => { const d = [...this.done].filter(s => s.weight > 3); const a = d.reduce((n, s) => n + s.took, 0), b = d.reduce((n, s) => n + s.weight, 0); return b ? a / b : 1; })();
    for (const [s, at] of this.running) work += Math.min(.95 * s.weight, (now - at) / 1000 / pace);
    const part = Math.min(.995, work / this.total);
    $('bar').value = part;
    this.show?.progress(part);
    $('percent').textContent = `${Math.floor(part * 100)} % (${this.done.size} of ${this.steps.length} steps)`;
    document.title = `${Math.floor(part * 100)} % · Sloptona 64 ROM builder`;
    const left = this.seconds() / part * (1 - part);
    $('time').textContent = `${clock(this.seconds() * 75)} so far${this.done.size > 12 ? `, about ${left > 90 ? Math.round(left / 60) + ' minutes' : 'a minute'} left` : ''}`;
    this.list();
  }
  list() {
    const text = [...this.running.keys()].map(s => s.say);
    if ($('now').dataset.now !== text.join()) { $('now').dataset.now = text.join(); $('now').replaceChildren(...text.map(t => Object.assign(document.createElement('li'), { textContent: t }))); }
  }
}

$('build').onclick = async () => {
  const low = $('low').checked, jobs = low ? 1 : +$('cores').value, saturn = version === 'saturn';
  stage?.stop();
  build = new Build(version, jobs, low, simple ? null : (stage = new Show()));
  document.querySelectorAll('.during').forEach(x => { x.hidden = false; });
  if (simple) $('stage').hidden = true;
  ready();
  $('arcade').disabled = $('saturn').disabled = true;
  $('files').hidden = $('failed').hidden = $('done').hidden = true;
  $('work').hidden = false;
  $('log').textContent = '';
  $('work-title').textContent = `Building the ${saturn ? 'Arcade + Saturn' : 'Arcade'} version`;
  $('percent').textContent = 'Initializing Builder';
  $('bar').value = 0; $('time').textContent = ''; $('now').replaceChildren(); delete $('now').dataset.now;
  say(`Building the ${saturn ? 'Arcade + Saturn' : 'Arcade'} version with ${jobs} step${jobs > 1 ? 's' : ''} at a time on ${cores} cores${low ? ', in low-memory mode' : `, up to ${budget} MB`}${simple ? ', plain' : ''}.`);
  $('work').scrollIntoView({ behavior: 'smooth', block: 'nearest' });
  const leaving = e => e.preventDefault();
  addEventListener('beforeunload', leaving);
  let awake = null;
  try { awake = await navigator.wakeLock.request('screen'); } catch { /* the screen may sleep; the build goes on */ }
  let made = false;
  try {
    const rom = await build.run(), name = saturn ? 'sloptona64-saturn.z64' : 'sloptona64.z64';
    if (rom.size > 64 << 20) throw new Error(`the ROM came out at ${(rom.size / 1048576).toFixed(1)} MB, more than the 64 MB a flash cart takes`);
    const hash = [...new Uint8Array(await crypto.subtle.digest('SHA-256', await rom.arrayBuffer()))].map(b => b.toString(16).padStart(2, '0')).join('');
    if ($('download').href) URL.revokeObjectURL($('download').href);
    $('download').href = URL.createObjectURL(new Blob([rom], { type: 'application/octet-stream' }));
    $('download').download = name;
    $('download').textContent = `Download ${name} (${(rom.size / 1048576).toFixed(1)} MB)`;
    const known = PAGE.expected[version] === hash;
    $('check').className = known ? 'good' : '';
    $('check').textContent = known ? `Checked: exactly the ROM that was tested. Built in ${clock(build.seconds() * 75)}.` :
      `Built in ${clock(build.seconds() * 75)}. It differs from the ROM that was tested${saturn ? ', as it does with the European disc, or an image made with another drive or program' : ''}: it should work, but that exact file has not been tried. SHA-256: ${hash}`;
    say(`Done in ${clock(build.seconds() * 75)}. ${name}: ${rom.size} bytes, SHA-256 ${hash}`);
    $('done').hidden = false;
    made = true;
    stage?.finish();
    document.title = 'Ready · Sloptona 64 ROM builder';
    $('done').scrollIntoView({ behavior: 'smooth', block: 'nearest' });
  } catch (e) {
    $('failed').hidden = false;
    $('failed-text').textContent = e.message === 'stopped' ? 'You stopped it. Nothing was saved.' : `${e.message}. If it happens again, close other programs and ${low ? 'other tabs' : 'choose the low-memory mode'}.`;
    document.title = 'Sloptona 64 ROM builder';
  }
  removeEventListener('beforeunload', leaving);
  awake?.release().catch(() => {});
  build = null;
  if (made && stage) {         // the car stays past the line, with its music
    $('bar').value = 1; $('work-title').textContent = 'Finished';
    document.querySelectorAll('.during').forEach(x => { x.hidden = true; });
  } else { stage?.stop(); $('work').hidden = true; }
  $('arcade').disabled = $('saturn').disabled = false;
  ready();
};
$('stop').onclick = () => build && build.no && build.no(new Error('stopped'));
$('again').onclick = () => { $('failed').hidden = true; $('files').hidden = false; };
