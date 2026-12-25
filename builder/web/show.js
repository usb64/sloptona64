// The show while the ROM is built: the visitor's own car, road and trees (show.py) and the arcade's music and calls. The car's
// place on the road is the progress. Nothing here touches the build: without WebGL or sound it goes on the same.
class Sounds {
  constructor() {                                     // in the click that starts the build: a browser lets a page sound only from one
    this.muted = false;
    this.buffers = new Map(); this.played = [];
    try { this.context = new AudioContext(); this.out = this.context.createGain(); this.out.connect(this.context.destination); } catch { this.context = null; }
  }
  async add(name, wav) { if (this.context) this.buffers.set(name, await this.context.decodeAudioData(wav)); }
  play(name, volume = 1, then) {
    const buffer = this.buffers.get(name);
    if (!buffer || !this.context) return;
    this.context.resume().catch(() => {});
    const from = this.context.createBufferSource(), level = this.context.createGain();
    from.buffer = buffer; level.gain.value = volume;
    from.connect(level).connect(this.out);
    if (then) from.onended = () => { if (!this.over) then(); };
    from.start();
    this.played.push(name);
    if (volume < 1) { this.song?.stop(); this.song = from; this.music = level; } else if (this.music) {      // the music steps back for a call
      const g = this.music.gain, t = this.context.currentTime, d = buffer.duration;
      g.cancelScheduledValues(t); g.setTargetAtTime(.25, t, .08); g.setTargetAtTime(.7, t + d, .3);
    }
  }
  mute(on) { this.muted = on; if (this.context) this.out.gain.value = on ? 0 : 1; }
  close() { this.over = true; this.context?.close().catch(() => {}); }
}

class Road {
  // bin: show.py's file. Throws where the browser has no WebGL.
  constructor(canvas, bin) {
    this.canvas = canvas; this.part = 0; this.shown = 0; this.way = 0; this.speed = 0; this.goal = false;
    const size = new DataView(bin).getUint32(0, true), at = 4 + size;
    const show = this.show = JSON.parse(new TextDecoder().decode(new Uint8Array(bin, 4, size)));
    const gl = this.gl = canvas.getContext('webgl', { antialias: true, alpha: true, premultipliedAlpha: false });
    if (!gl) throw new Error('no WebGL');
    const shader = (kind, text) => { const s = gl.createShader(kind); gl.shaderSource(s, text); gl.compileShader(s); gl.attachShader(this.program, s); };
    this.program = gl.createProgram();
    shader(gl.VERTEX_SHADER, `attribute vec3 place; attribute vec2 uv; attribute vec4 light; uniform mat4 model, view; uniform vec2 slide; varying vec2 t; varying vec3 c; varying float far;
      void main() { vec4 p = view * (model * vec4(place, 1.)); p.z -= light.w * 2e-6 * p.w; gl_Position = p; t = uv + slide; c = light.rgb; far = p.w; }`);
    shader(gl.FRAGMENT_SHADER, `precision mediump float; uniform sampler2D picture; uniform vec4 tint; varying vec2 t; varying vec3 c; varying float far;
      void main() { vec4 k = texture2D(picture, t); if (k.a < .5) discard; gl_FragColor = vec4(mix(k.rgb * c * tint.rgb, vec3(.62, .8, .95), clamp((far - 26.) / 90., 0., .55)), tint.a); }`);
    gl.linkProgram(this.program);
    if (!gl.getProgramParameter(this.program, gl.LINK_STATUS)) throw new Error('no WebGL program');
    gl.useProgram(this.program);
    const place = n => gl.getAttribLocation(this.program, n), u = n => gl.getUniformLocation(this.program, n);
    this.a = [place('place'), place('uv'), place('light')]; this.u = { model: u('model'), view: u('view'), tint: u('tint'), slide: u('slide') };
    for (const a of this.a) gl.enableVertexAttribArray(a);
    // The pictures: repeated or mirrored as the arcade's; all are powers of two.
    const picture = (w, h, bytes, mirror = [0, 0]) => {
      const t = gl.createTexture();
      gl.bindTexture(gl.TEXTURE_2D, t);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, w, h, 0, gl.RGBA, gl.UNSIGNED_BYTE, bytes);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, mirror[0] ? gl.MIRRORED_REPEAT : gl.REPEAT);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, mirror[1] ? gl.MIRRORED_REPEAT : gl.REPEAT);
      gl.generateMipmap(gl.TEXTURE_2D);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
      return t;
    };
    this.pictures = show.textures.map(t => picture(t.w, t.h, new Uint8Array(bin, at + t.at, t.w * t.h * 4), t.mirror));
    this.white = picture(1, 1, new Uint8Array([255, 255, 255, 255]));
    this.checks = picture(2, 2, new Uint8Array([20, 20, 20, 255, 245, 245, 245, 255, 245, 245, 245, 255, 20, 20, 20, 255]));
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
    const buffer = data => { const b = gl.createBuffer(); gl.bindBuffer(gl.ARRAY_BUFFER, b); gl.bufferData(gl.ARRAY_BUFFER, data, gl.STATIC_DRAW); return b; };
    const mesh = list => list.map(m => ({ sky: m.texture === show.sky, picture: m.texture < 0 ? this.white : this.pictures[m.texture], count: m.count, buffer: buffer(new Uint8Array(bin, at + m.at, m.count * 36)) }));
    this.body = mesh(show.body); this.wheels = show.wheels.map(mesh);
    const quad = (picture, corners) => ({ picture, count: 6, buffer: buffer(new Float32Array([0, 1, 2, 0, 2, 3].flatMap(i => [...corners[i], 1, 1, 1, 0]))) });
    // The road 21 units wide, its picture 48 long (as Beginner's); grass on both sides; the line at the goal.
    this.road = quad(this.pictures[show.road], [[-150, 0, -10.5, 0, -150 / 48], [150, 0, -10.5, 0, 150 / 48], [150, 0, 10.5, 1, 150 / 48], [-150, 0, 10.5, 1, -150 / 48]]);
    this.grass = quad(this.white, [[-300, -.05, -160, 0, 0], [300, -.05, -160, 1, 0], [300, -.05, 60, 1, 1], [-300, -.05, 60, 0, 1]]);
    this.line = quad(this.checks, [[0, .02, -10.5, 0, 0], [2.4, .02, -10.5, 1, 0], [2.4, .02, 10.5, 1, 8], [0, .02, 10.5, 0, 8]]);
    this.shade = quad(this.white, [[-2.5, .03, -1.15, 0, 0], [2.5, .03, -1.15, 1, 0], [2.5, .03, 1.15, 1, 1], [-2.5, .03, 1.15, 0, 1]]);
    this.trees = show.trees.map(t => quad(this.pictures[t.texture], t.quad.map(([x, y, s, r]) => [x, y, 0, s, r])));
    // Two rows of them, always the same.
    let seed = 7;
    const any = () => (seed = seed * 16807 % 2147483647) / 2147483647;
    this.places = Array.from({ length: 34 }, (_, i) => ({ x: i * 9 + any() * 5, z: i & 1 ? -24 - any() * 5 : -34 - any() * 12, kind: Math.floor(any() * this.trees.length), size: .32 + any() * .16 })).sort((a, b) => a.z - b.z);
    gl.enable(gl.DEPTH_TEST); gl.depthFunc(gl.LEQUAL); gl.enable(gl.BLEND); gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA);
    // Drawn 30 times a second, less where that takes the computer long: the build needs it more.
    this.pause = 33; this.last = performance.now();
    const calm = matchMedia('(prefers-reduced-motion: reduce)').matches;
    const tick = () => {
      if (this.over) return;
      const t0 = performance.now();
      if (!canvas.hidden && canvas.offsetParent && !document.hidden) { this.draw(Math.min(.2, (t0 - this.last) / 1000), calm); gl.finish(); }
      this.last = t0;
      if (this.goal && this.speed < .05 && this.shown > .999) return;        // it stands past the line: nothing moves any more
      const took = performance.now() - t0;
      this.pause = calm ? 1000 : Math.max(33, Math.min(250, took * 8));
      this.timer = setTimeout(() => requestAnimationFrame(tick), this.pause - Math.min(16, took));
    };
    tick();
  }
  progress(part) { this.part = part; }
  finish() { this.part = 1; this.goal = true; }
  stop() { this.over = true; clearTimeout(this.timer); this.gl.getExtension('WEBGL_lose_context')?.loseContext(); }

  one(mesh, model, tint = [1, 1, 1, 1]) {
    const gl = this.gl;
    gl.uniformMatrix4fv(this.u.model, false, model);
    gl.uniform4fv(this.u.tint, tint);
    for (const m of Array.isArray(mesh) ? mesh : [mesh]) {
      gl.bindTexture(gl.TEXTURE_2D, m.picture);
      gl.uniform2f(this.u.slide, m.sky ? -this.way * .0165 % 1 : 0, 0);      // the sky in the windows, at the game's pace
      gl.bindBuffer(gl.ARRAY_BUFFER, m.buffer);
      gl.vertexAttribPointer(this.a[0], 3, gl.FLOAT, false, 36, 0);
      gl.vertexAttribPointer(this.a[1], 2, gl.FLOAT, false, 36, 12);
      gl.vertexAttribPointer(this.a[2], 4, gl.FLOAT, false, 36, 20);
      gl.drawArrays(gl.TRIANGLES, 0, m.count);
    }
  }
  draw(dt, calm) {
    const gl = this.gl, c = this.canvas, scale = Math.min(2, devicePixelRatio || 1), w = Math.round(c.clientWidth * scale), h = Math.round(c.clientHeight * scale);
    if (!w || !h) return;
    if (c.width !== w || c.height !== h) { c.width = w; c.height = h; }
    gl.viewport(0, 0, w, h);
    gl.clearColor(0, 0, 0, 0); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
    // The car eases to its place; the road runs under it, and stops with it past the line.
    this.shown += (this.part - this.shown) * Math.min(1, dt * 1.5);
    this.speed += ((this.goal ? 0 : 34) - this.speed) * Math.min(1, dt * (this.goal ? .8 : .6));
    if (!calm) this.way += this.speed * dt;
    const aspect = w / h, tall = .3, wide = tall * aspect, eye = [0, 3.5, 13], tilt = .17, near = 1, far = 400;
    // The picture's width at the car's distance: the car goes from its left end to its right one.
    const half = Math.max(1, wide * 13.2 - 3), x = -half + 2 * half * this.shown;
    const ct = Math.cos(tilt), st = Math.sin(tilt), a = -(far + near) / (far - near), b = -2 * far * near / (far - near);
    // projection * turn about x * move by -eye, by columns
    const row = (r, k) => [[1 / wide, 0, 0], [0, ct / tall, -st / tall], [0, st * a, ct * a], [0, -st, -ct]][r][k];
    const view = new Float32Array(16);
    for (let k = 0; k < 3; ++k) for (let r = 0; r < 4; ++r) view[k * 4 + r] = row(r, k);
    for (let r = 0; r < 4; ++r) view[12 + r] = -(row(r, 0) * eye[0] + row(r, 1) * eye[1] + row(r, 2) * eye[2]) + (r === 2 ? b : 0);
    gl.uniformMatrix4fv(this.u.view, false, view);
    const move = (x, y, z, s = 1) => new Float32Array([s, 0, 0, 0, 0, s, 0, 0, 0, 0, s, 0, x, y, z, 1]);
    this.one(this.grass, move(0, 0, 0), [.27, .5, .2, 1]);
    this.one(this.road, move(-(this.way % 48), 0, 0), [.5, .5, .5, 1]);
    const round = 34 * 9;
    for (const t of this.places) this.one(this.trees[t.kind], move(((t.x - this.way) % round + round) % round - round / 2, 0, t.z, t.size), [1.5, 1.5, 1.5, 1]);
    this.one(this.line, move(half + .6, 0, 0));
    this.one(this.line, move(-half - 4.8, 0, 0));
    // The car: its nose is at +z in its own space, a left-handed one; here it drives to the right.
    const car = (px, py, pz, spin) => {
      const cs = Math.cos(spin), sn = Math.sin(spin);
      const m = [0, 0, 1, 0, sn, cs, 0, 0, cs, -sn, 0, 0, 0, 0, 0, 1];
      m[12] = x + pz; m[13] = py + bounce; m[14] = px;
      return new Float32Array(m);
    };
    const bounce = calm ? 0 : Math.sin(this.way * .9) * .012 + Math.sin(this.way * 2.3) * .008;
    this.one(this.shade, move(x, 0, 0), [0, 0, 0, .45]);
    this.one(this.body, car(0, .02, 0, 0));
    for (const [i, [px, py, pz]] of WHEEL_PLACES.entries()) this.one(this.wheels[i & 1], car(px, py, pz, this.way / py));
  }
}
const WHEEL_PLACES = [[-.46, .37, 1.4], [.46, .37, 1.4], [-.46, .37, -1.4], [.46, .37, -1.4]];     // left and right, front and back
