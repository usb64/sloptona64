// A worker of its own for one .7z or .rar (libarchive: unpack/unpack.c, before this in the kit's file): the files wanted of it come back
// as Blobs. It only reads the file it is given, a piece at a time; its memory is limited, and the page ends it after each archive.
'use strict';
onmessage = async ({ data: { file, wasm, sizes, names, room, most } }) => {
  const reader = new FileReaderSync(), refuse = why => { throw { why }; }, wanted = new RegExp(names, 'i');
  let told = Date.now(), read = 0;
  const tell = () => { if (Date.now() - told > 250) { told = Date.now(); postMessage({ part: file.size ? read / file.size : 0 }); } };
  let m;
  try {
    m = await unpacker({
      wasmBinary: wasm, print() {}, printErr() {},
      fromFile(at, heap, to, size) {
        try { heap.set(new Uint8Array(reader.readAsArrayBuffer(file.slice(at, at + size))), to); } catch { return -1; }
        read = at + size; tell();
        return size;
      },
    });
    const text = p => p ? m.UTF8ToString(p, 4096) : '', files = [];
    const damaged = () => {
      const e = text(m._unpack_error());
      refuse(m._unpack_locked() || /passphrase|encrypt|crypto/i.test(e) ? 'locked' : /memory|allocate/i.test(e) ? 'memory' : /support|unavailable|unknown codec/i.test(e) ? 'unread' : 'damaged');
    };
    if (!m._unpack_open(file.size)) damaged();
    for (let kind; (kind = m._unpack_next());) {
      if (kind < 0) damaged();
      if (--most < 0) refuse('many');
      if (kind !== 1) continue;                    // folders and links: nothing to follow them to
      const name = text(m._unpack_name()), size = m._unpack_size();
      if (size > room) refuse('large');            // (what is passed over counts too: it is unpacked to get past it)
      tell();
      const keep = wanted.test(name) || sizes.includes(size);
      if (!keep && size >= 0) { room -= size; files.push({ name, size }); continue; }
      if (m._unpack_locked()) refuse('locked');
      const blobs = []; let parts = [], held = 0, got = 0;
      for (let n; (n = m._unpack_more());) {
        if (n < 0) damaged();
        got += n; room -= n;
        if (room < 0) refuse('large');
        if (size >= 0 && got > size) refuse('damaged');      // more than it said
        tell();
        if (!keep) continue;
        const p = m._unpack_bytes();
        parts.push(m.HEAPU8.slice(p, p + n)); held += n;
        if (held >= 16 << 20) { blobs.push(new Blob(parts)); parts = []; held = 0; }
      }
      if (size >= 0 && got !== size) refuse('damaged');
      files.push({ name, size: got, blob: keep ? new Blob([...blobs, ...parts]) : null });
    }
    postMessage({ files });
  } catch (e) {
    postMessage({ why: e && e.why || (/memory/i.test(e && e.message) ? 'memory' : 'damaged') });      // a fault in the decoder: the file made it
  }
};
