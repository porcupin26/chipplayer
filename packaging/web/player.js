// The page around the player, for browsers: picture, sound, mouse, touch, keys, files.
(async () => {
  'use strict';
  const AHEAD = 4096, RING = 1 << 14, MOST_PIXELS = 3e6;
  const KEYS = { Enter: 0, Escape: 1, Backspace: 2, ' ': 3, ArrowLeft: 4, ArrowRight: 5, ArrowUp: 6, ArrowDown: 7, PageUp: 8, PageDown: 9, Tab: 14, Home: 15, End: 16, Delete: 17, MediaPlayPause: 3, MediaTrackNext: 10, MediaTrackPrevious: 11 };
  const $ = (id) => document.getElementById(id);
  const canvas = $('screen'), field = $('field'), files = $('files');
  const touch = matchMedia('(pointer: coarse)').matches;
  let player, typing = false, started = false;

  const fail = (text) => { if (!started) $('state').textContent = text; };
  addEventListener('error', (e) => fail('It could not start: ' + e.message));
  addEventListener('unhandledrejection', (e) => fail('It could not start: ' + e.reason));
  if (!self.crossOriginIsolated || typeof SharedArrayBuffer === 'undefined' || !window.AudioWorkletNode) {
    fail('This browser is too old for the player, or forbids what it needs. Current versions of Chrome, Edge, Firefox and Safari work. There are also apps to install: see About.');
    return;
  }

  // --- settings and typing ---------------------------------------------------------------------------
  const page = {
    kept() {
      let text = null;
      try { text = localStorage.getItem('settings'); } catch { /* not allowed here */ }
      // This page comes from a tune server, so a new visitor is connected to it.
      return text || JSON.stringify({ server: location.origin, bundle: '/' });
    },
    keep(text) { try { localStorage.setItem('settings', text); } catch { /* full, or not allowed */ } },
    keptMine() { try { return localStorage.getItem('mine') || ''; } catch { return ''; } }, // what was played here, for STATS
    keepMine(text) { try { localStorage.setItem('mine', text); } catch { /* full, or not allowed */ } },
    // Where the list was, for a page that is loaded again. It is kept as long as the tab is.
    place(text) { try { sessionStorage.setItem('place', text); } catch { /* not allowed here */ } },
    placed() { try { return sessionStorage.getItem('place') || ''; } catch { return ''; } },
    typing(on, text, secret) {
      if (!touch) return;                          // keys arrive by themselves
      typing = !!on;
      $('typing').style.display = on ? 'block' : 'none';
      if (!on) { field.blur(); return; }
      field.type = secret ? 'password' : 'text';
      field.value = text;
      field.focus();
      field.setSelectionRange(text.length, text.length); // to go on or to correct it, not to begin anew
    },
    title: '', file: '', on: false,
    playing(on, title, file) {
      page.title = title; page.file = file; page.on = !!on;
      document.title = title ? title + ' \u00b7 ChipPlayer' : 'ChipPlayer';
      if ('mediaSession' in navigator) {
        if (title) navigator.mediaSession.metadata = new MediaMetadata({ title, artist: 'ChipPlayer' });
        navigator.mediaSession.playbackState = on ? 'playing' : 'paused';
      }
    },
    openFiles() { files.click(); },
    report() { open('https://github.com/porcupin26/chipplayer/issues', '_blank', 'noopener'); },
    discussions() { open('https://github.com/porcupin26/chipplayer/discussions', '_blank', 'noopener'); },
    about() { open('/about', '_blank', 'noopener'); },
  };
  const typed = (done) => {
    if (!typing) return;
    typing = false;
    $('typing').style.display = 'none';
    field.blur();
    player.ccall('app_text', null, ['string', 'number'], [field.value, done ? 1 : 0]);
  };
  field.addEventListener('keydown', (e) => {
    e.stopPropagation();
    if (e.key === 'Enter') { e.preventDefault(); typed(true); } else if (e.key === 'Escape') typed(false);
  });
  field.addEventListener('blur', () => typed(false));

  // --- the picture -------------------------------------------------------------------------------------
  const gl = canvas.getContext('webgl', { alpha: false, antialias: false, depth: false });
  if (!gl) { fail('The player needs WebGL, which this browser has switched off.'); return; }
  let width = 0, height = 0, ratio = 1, pixels;
  const openGl = () => {
    const shader = (type, text) => { const s = gl.createShader(type); gl.shaderSource(s, text); gl.compileShader(s); return s; };
    const p = gl.createProgram();
    gl.attachShader(p, shader(gl.VERTEX_SHADER, 'attribute vec2 a;varying vec2 v;void main(){v=vec2(a.x,1.-a.y);gl_Position=vec4(a*2.-1.,0.,1.);}'));
    gl.attachShader(p, shader(gl.FRAGMENT_SHADER, 'precision highp float;varying vec2 v;uniform sampler2D t;void main(){gl_FragColor=vec4(texture2D(t,v).bgr,1.);}'));
    gl.linkProgram(p);
    gl.useProgram(p);
    gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([0, 0, 1, 0, 0, 1, 1, 1]), gl.STATIC_DRAW);
    gl.enableVertexAttribArray(0);
    gl.vertexAttribPointer(gl.getAttribLocation(p, 'a'), 2, gl.FLOAT, false, 0, 0);
    gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
    for (const w of [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T]) gl.texParameteri(gl.TEXTURE_2D, w, gl.CLAMP_TO_EDGE);
    for (const f of [gl.TEXTURE_MIN_FILTER, gl.TEXTURE_MAG_FILTER]) gl.texParameteri(gl.TEXTURE_2D, f, gl.LINEAR);
  };
  const measure = () => {
    const w = Math.max(200, innerWidth), h = Math.max(200, innerHeight);
    ratio = Math.min(devicePixelRatio || 1, Math.sqrt(MOST_PIXELS / (w * h))); // very fine screens are drawn a little coarser
    width = Math.round(w * ratio);
    height = Math.round(h * ratio);
    canvas.width = width;
    canvas.height = height;
    pixels = new Uint8Array(width * height * 4);   // WebGL takes no shared memory
    gl.viewport(0, 0, width, height);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, width, height, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
  };
  openGl();
  measure();
  canvas.addEventListener('webglcontextlost', (e) => e.preventDefault());
  canvas.addEventListener('webglcontextrestored', () => { openGl(); measure(); player._app_resize(width, height, ratio); });

  // --- start ---------------------------------------------------------------------------------------------
  const memory = new WebAssembly.Memory({ initial: 4096, maximum: 4096, shared: true });
  player = await ChipPlayer({ page, wasmMemory: memory, locateFile: (name) => new URL(name, document.baseURI).href, mainScriptUrlOrBlob: new URL('chipplayer.js', document.baseURI).href });
  const audio = new AudioContext({ latencyHint: 'playback' });
  const at = player._app_start(width, height, ratio, audio.sampleRate, AHEAD, touch ? 2 : 1);
  await audio.audioWorklet.addModule('sound.js');
  const node = new AudioWorkletNode(audio, 'chip', { numberOfInputs: 0, outputChannelCount: [2] });
  node.port.postMessage({ memory: memory.buffer, at, size: RING });
  node.connect(audio.destination);
  // Browsers stay silent until the visitor has pressed something.
  const wake = () => { if (audio.state !== 'running') audio.resume(); };
  for (const what of ['pointerdown', 'pointerup', 'keydown']) addEventListener(what, wake, true);

  const seconds = () => performance.now() / 1000;
  const frame = () => {
    requestAnimationFrame(frame);
    const from = player._app_frame(seconds());
    if (!from) return;
    pixels.set(new Uint8Array(memory.buffer, from, pixels.length));
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, width, height, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
    if (!started) { started = true; $('note').classList.add('gone'); }
  };
  requestAnimationFrame(frame);
  setInterval(() => { if (document.hidden) player._app_tick(seconds()); }, 500);
  setInterval(() => player._app_save(), 10000);
  document.addEventListener('visibilitychange', () => { if (document.hidden) player._app_save(); });
  addEventListener('pagehide', () => player._app_save());
  let later = 0;
  addEventListener('resize', () => { clearTimeout(later); later = setTimeout(() => { if (typing) return; measure(); player._app_resize(width, height, ratio); }, 80); });

  // --- mouse, touch, keys ------------------------------------------------------------------------------------
  let finger = null;
  const point = (what, e) => player._app_pointer(what, e.clientX * ratio, e.clientY * ratio);
  canvas.addEventListener('pointerdown', (e) => {
    if (finger !== null || (e.pointerType === 'mouse' && e.button)) return;
    finger = e.pointerId;
    canvas.setPointerCapture(finger);
    point(0, e);
  });
  canvas.addEventListener('pointermove', (e) => { if (e.pointerId === finger) point(1, e); });
  for (const what of ['pointerup', 'pointercancel']) canvas.addEventListener(what, (e) => { if (e.pointerId === finger) { finger = null; point(2, e); } });
  // After a touch, browsers play a mouse click as well, which would take the keyboard away from the field again.
  for (const what of ['touchend', 'mousedown']) canvas.addEventListener(what, (e) => e.preventDefault(), { passive: false });
  canvas.addEventListener('wheel', (e) => {
    e.preventDefault();
    const by = e.deltaMode === 0 ? e.deltaY / 100 : e.deltaMode === 1 ? e.deltaY / 3 : e.deltaY * 4;
    player._app_wheel(e.clientX * ratio, e.clientY * ratio, -by);
  }, { passive: false });
  addEventListener('keydown', (e) => {
    if (typing) return;
    const text = player._app_wants_text(), command = e.ctrlKey || e.metaKey;
    if (command && e.key.toLowerCase() === 'a' && text) player._app_press(13);
    else if (command && e.key.toLowerCase() === 'o' && !text) files.click();
    else if (command || e.altKey) return;
    else if (text && e.key.length === 1) player.ccall('app_type', null, ['string'], [e.key]);
    else if (!text && (e.key === 'n' || e.key === 'p')) player._app_press(e.key === 'n' ? 10 : 11);
    else if (e.key in KEYS) { if (e.key === ' ' && e.repeat) return; player._app_press(KEYS[e.key]); }
    else return;
    e.preventDefault();
  });
  addEventListener('paste', (e) => { if (!typing && player._app_wants_text()) player.ccall('app_type', null, ['string'], [e.clipboardData.getData('text').split(/[\r\n]/)[0]]); });
  if ('mediaSession' in navigator)
    for (const [what, key] of [['play', 3], ['pause', 3], ['nexttrack', 10], ['previoustrack', 11]])
      try { navigator.mediaSession.setActionHandler(what, () => player._app_press(key)); } catch { /* not known here */ }

  // --- the visitor's own files, which never leave the browser ----------------------------------------------------
  const add = async (list) => {
    for (const f of list) {
      if (f.size > 32 << 20) continue;
      const data = new Uint8Array(await f.arrayBuffer()), p = player._malloc(data.length || 1);
      new Uint8Array(memory.buffer, p, data.length).set(data);
      player.ccall('app_add', null, ['string', 'number', 'number'], [f.name, p, data.length]);
      player._free(p);
    }
    player._app_open_added();
  };
  files.addEventListener('change', () => { if (files.files.length) add([...files.files]); files.value = ''; });
  addEventListener('dragover', (e) => e.preventDefault());
  addEventListener('drop', (e) => { e.preventDefault(); if (e.dataTransfer.files.length) { wake(); add([...e.dataTransfer.files]); } });

  // Only a page that brings game.js has games.
  if (typeof ChipGames !== 'undefined') window.chipGames = await ChipGames.offer({ audio, title: () => page.title, file: () => page.file, playing: () => page.on, play: (on) => player._app_play(on ? 1 : 0),
    offer: (label, action) => { page.accept = action; player.ccall('app_offer', null, ['string'], [label]); }, stage: () => [0, 1, 2, 3].map((i) => player._app_stage(i) / ratio) });
})();
