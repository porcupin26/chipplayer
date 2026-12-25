// Experimental: plays a game over the player's voices. An emulator is a file of its own, which is fetched when somebody wants to play.
'use strict';
const ChipGames = (() => {
  // What can be held, and what holds it: keys by their place on the keyboard (KeyboardEvent.code), and parts of a gamepad or joystick,
  // 'b0' a button and 'a1-' an axis, with '2.' before it on the second one. What is held is one of libretro's numbers for a pad's buttons,
  // from 100 on those of the other player, and from 1000 on libretro's codes for a computer's keys.
  const joystick = (n) => [[4, 'Up'], [5, 'Down'], [6, 'Left'], [7, 'Right'], [0, 'Fire']].map(([pad, name]) => [pad + n, name]);
  const gamepad = (n) => [[4, 'Up'], [5, 'Down'], [6, 'Left'], [7, 'Right'], [8, 'A'], [0, 'B'], [2, 'Select'], [3, 'Start']].map(([pad, name]) => [pad + n, name]);
  const CONTROLS = {
    c64: [['Joystick 2', joystick(0)], ['Joystick 1', joystick(100)],
      ['Function keys', [1, 2, 3, 4, 5, 6, 7, 8].map((n) => [1281 + n, 'F' + n])],
      ['Other keys', [[1027, 'RUN/STOP'], [1280, 'RESTORE'], [1032, 'SPACE'], [1013, 'RETURN'], [1304, 'SHIFT'], [1306, 'C='], [1009, 'CTRL'], [1008, 'INST/DEL'],
        [1278, 'CLR/HOME'], [1096, '\u2190 key'], [1273, 'Cursor up'], [1274, 'Cursor down'], [1276, 'Cursor left'], [1275, 'Cursor right']]]],
    console: [['Player 1', gamepad(0)], ['Player 2', gamepad(100)]] };
  const pads = (kind) => CONTROLS[kind].flatMap(([, rows]) => rows.map(([pad]) => pad));
  const STICK = { b12: 4, b13: 5, b14: 6, b15: 7, 'a1-': 4, 'a1+': 5, 'a0-': 6, 'a0+': 7 };
  const both = (one) => ({ ...one, ...Object.fromEntries(Object.entries(one).filter(([, pad]) => pad < 100).map(([k, pad]) => ['2.' + k, pad + 100])) });
  const ARROWS = { ArrowUp: 4, ArrowDown: 5, ArrowLeft: 6, ArrowRight: 7 };
  const USUAL = {
    c64: { key: { ...ARROWS, ControlLeft: 0, ControlRight: 0, Numpad8: 104, Numpad2: 105, Numpad4: 106, Numpad6: 107, Numpad0: 100,
      ...Object.fromEntries([1, 2, 3, 4, 5, 6, 7, 8].map((n) => ['F' + n, 1281 + n])), Escape: 1027, PageUp: 1280, Space: 1032, Enter: 1013, ShiftLeft: 1304, ShiftRight: 1304,
      AltLeft: 1306, Tab: 1009, Backspace: 1008, Home: 1278, Backquote: 1096 }, stick: both({ ...STICK, b0: 0, b1: 0 }) },
    console: { key: { ...ARROWS, KeyZ: 0, KeyX: 8, Enter: 3, ShiftLeft: 2, ShiftRight: 2, KeyW: 104, KeyS: 105, KeyA: 106, KeyD: 107, KeyG: 108, KeyF: 100, KeyR: 102, KeyT: 103 },
      stick: both({ ...STICK, b0: 0, b1: 8, b8: 2, b9: 3 }) } };
  const kindOf = (system) => system === 'c64' ? 'c64' : 'console';
  const chosen = (() => {
    const all = structuredClone(USUAL);
    try {
      const kept = JSON.parse(localStorage.getItem('game-keys')) || {};
      for (const kind in all) {
        const can = pads(kind), then = kept.can?.[kind] || can.filter((n) => n < 100 || (kept.special && [1027, 1280, 1306, 1009, 1278].includes(n)));
        for (const by of ['key', 'stick']) {
          const from = kept[kind]?.[by];
          if (!from || typeof from !== 'object') continue;
          const mine = all[kind][by] = Object.fromEntries(Object.entries(from).filter(([, pad]) => can.includes(pad)));
          for (const [code, pad] of Object.entries(USUAL[kind][by])) if (!then.includes(pad)) mine[code] ??= pad;   // what could not be chosen yet
        }
      }
    } catch { /* not allowed here, or not ours */ }
    return all;
  })();
  const keep = () => { try { localStorage.setItem('game-keys', JSON.stringify({ ...chosen, can: { c64: pads('c64'), console: pads('console') } })); } catch { /* full, or not allowed */ } };
  const sticks = () => {                         // everything that is held on any gamepad
    const held = new Set();
    [...navigator.getGamepads?.() || []].filter((g) => g).slice(0, 2).forEach((g, n) => {
      const which = n ? '2.' : '';
      g.buttons.forEach((b, i) => { if (b.pressed) held.add(which + 'b' + i); });
      g.axes.forEach((v, i) => { if (v >= -1 && v <= 1 && Math.abs(v) > .5) held.add(which + 'a' + i + (v < 0 ? '-' : '+')); });
    });
    return held;
  };
  const KEYS = { Enter: 13, Space: 32, Backspace: 8, ShiftLeft: 304, ShiftRight: 303, Insert: 277, Delete: 127, End: 279, PageDown: 281 };
  for (let i = 1; i <= 12; ++i) KEYS['F' + i] = 281 + i;
  const script = (src) => new Promise((ok, no) => { const s = document.createElement('script'); s.src = src; s.onload = ok; s.onerror = () => no(Error('The emulator could not be loaded')); document.head.append(s); });

  // game: { system: 'c64' | 'nes' | 'gb', file, title }. Gives an object with stop(), pause() and numbers for measuring.
  async function play(game, canvas, audio) {
    const t0 = performance.now(), computer = game.system === 'c64';
    let kind = null;
    await script('game-' + game.system + '.js');
    const [m, data] = await Promise.all([ChipGame({ locateFile: (n) => new URL(n, document.baseURI).href, print() {}, printErr() {} }),
      fetch(game.file).then((r) => { if (!r.ok) throw Error('The game could not be loaded'); kind = r.headers.get('X-Game-Kind'); return r.arrayBuffer(); })]);
    const path = kind ? '/game.' + kind : '/' + game.file.split('/').pop();
    m.FS.writeFile(path, new Uint8Array(data));
    if (!m.ccall('game_load', 'number', ['string', 'number'], [path, audio.sampleRate])) throw Error(m.ccall('game_error', 'string', [], []));
    await audio.audioWorklet.addModule('game-sound.js');
    const node = new AudioWorkletNode(audio, 'game', { numberOfInputs: 0, outputChannelCount: [2] });
    node.connect(audio.destination);
    const state = { fps: m._game_fps(), loading: performance.now() - t0, frames: 0, busy: 0, worst: 0, late: 0, dry: 0, ahead: 0, paused: false, fast: false, menu: false, swapped: false, m };
    let waiting = 0, since = performance.now(), over = false, image = null;
    node.port.onmessage = (e) => { [waiting, state.dry] = e.data; since = performance.now(); };
    const context = canvas.getContext('2d', { alpha: false });
    const fit = () => {                          // as large as there is room, in the shape of a television
      const room = canvas.parentElement.getBoundingClientRect(), shape = m._game_aspect() || 4 / 3, h = Math.min(room.height, room.width / shape);
      canvas.style.height = Math.floor(h) + 'px';
      canvas.style.width = Math.floor(h * shape) + 'px';
    };
    const watch = new ResizeObserver(fit);
    watch.observe(canvas.parentElement);
    const step = () => {
      const a = performance.now();
      m._game_run();
      const took = performance.now() - a;
      state.busy += took; state.worst = Math.max(state.worst, took); ++state.frames;
      const n = Math.round(audio.sampleRate / state.fps), p = m._game_sound(n) >> 2;
      if (state.fast) return;                    // too much of it to be heard
      const s = m.HEAPF32.slice(p, p + 2 * n);
      node.port.postMessage(s, [s.buffer]);
      waiting += n;
    };
    let due = performance.now();
    // A control is held as long as anything that stands for it is.
    const controls = kindOf(game.system), by = new Map();
    const hold = (what, pad, down) => {
      const all = by.get(pad) || by.set(pad, new Set()).get(pad);
      if (down) all.add(what); else all.delete(what);
      if (pad >= 1000) m._game_key(pad - 1000, all.size ? 1 : 0, 0); else m._game_pad(pad % 100, all.size ? 1 : 0, (pad >= 100) !== state.swapped ? 1 : 0);
    };
    const release = (some = () => true) => by.forEach((all, pad) => [...all].filter(some).forEach((what) => hold(what, pad, false)));
    const stick = () => {
      const now = sticks(), map = chosen[controls].stick;
      release((what) => what.startsWith('stick ') && !now.has(what.slice(6)));
      for (const what of now) if (map[what] !== undefined) hold('stick ' + what, map[what], true);
    };
    const away = () => release();
    addEventListener('blur', away);
    const frame = () => {
      if (over) return;
      requestAnimationFrame(frame);
      const now = performance.now();
      if (!state.menu) stick();
      if (state.paused || state.menu) { due = now; return; }
      // By the clock, and corrected by what the sound still has: 70 ms are wanted.
      const have = audio.state === 'running' ? (waiting / audio.sampleRate) * 1000 - (now - since) : 70;
      if (now - due > 250) { due = now; ++state.late; }
      let done = 0;
      if (state.fast) { while (performance.now() - now < 11) step(); due = performance.now(); }  // most of the time there is, for loading
      while (!state.fast && due <= now && done < 4) { step(); ++done; due += 1000 / state.fps * (have < 45 ? .9 : have > 110 ? 1.1 : 1); }
      const q = m._game_picture();
      if (!q) return;
      const w = m._game_width(), h = m._game_height();
      if (!image || image.width !== w || image.height !== h) { canvas.width = w; canvas.height = h; image = context.createImageData(w, h); fit(); }
      image.data.set(m.HEAPU8.subarray(q, q + 4 * w * h));
      context.putImageData(image, 0, 0);
    };
    requestAnimationFrame(frame);
    const key = (e) => {
      const down = e.type === 'keydown';
      if ((e.code === 'Escape' && !computer) || e.metaKey || state.menu) return;
      e.stopImmediatePropagation(); e.preventDefault();
      if (e.repeat) return;
      const pad = chosen[controls].key[e.code];
      if (pad !== undefined) hold(e.code, pad, down);
      else if (computer) { const c = KEYS[e.code] ?? (e.key.length === 1 ? e.key.toLowerCase().charCodeAt(0) : 0); if (c) m._game_key(c, down, e.key.length === 1 ? e.key.charCodeAt(0) : 0); }
    };
    addEventListener('keydown', key, true); addEventListener('keyup', key, true);
    state.press = (pad, down) => hold('finger', pad, down);
    state.release = release; state.kind = controls; state.system = game.system;
    state.swap = () => { release(); state.swapped = !state.swapped; };
    state.stop = () => { over = true; removeEventListener('blur', away); removeEventListener('keydown', key, true); removeEventListener('keyup', key, true); node.disconnect(); watch.disconnect(); m._game_stop(); };
    return state;
  }

  // The page around it: a button when the tune that plays has a game in games.json, and the game over the voices.
  // player: { playing(), play(on), audio, title(), file(), offer(label, action): a button among the player's own, stage(): x, y, width, height for the game }
  async function offer(player) {
    let games = [];
    try { games = await (await fetch('games.json')).json(); } catch { return; }
    // The same rules as game::Shelf::plain. The kind of tune says which machine: many games were made for several.
    const plain = (t) => t.toLowerCase().replace(/[(\[].*$/, '').replace(/_/g, ' ').replace(/^(the|a) /, '').replace(', the', '').replace(/[^\p{L}\p{N}]/gu, '');
    const SYSTEM = { sid: 'c64', psid: 'c64', rsid: 'c64', mus: 'c64', nsf: 'nes', nsfe: 'nes', gbs: 'gb' };
    const shelf = new Map();
    for (const g of games) { const k = g.system + ' ' + plain(g.title); if (!shelf.has(k)) shelf.set(k, g); }
    const box = document.createElement('div');
    box.id = 'game';
    box.innerHTML = '<header><b></b><button data-do="fast" title="Hurry, for loading">FAST</button><button data-do="pause">PAUSE</button><button data-do="swap" title="Exchange the joysticks in ports 1 and 2" data-on="c64">SWAP JOY</button><button data-do="keys" title="Choose keys and joystick buttons">KEYS</button><button data-do="large">LARGE</button><button data-do="close">CLOSE</button></header><main><canvas></canvas><div class="keys"></div></main>' +
      '<div class="pads"><div class="cross"><button data-pad="4">\u25b2</button><button data-pad="6">\u25c0</button><button data-pad="7">\u25b6</button><button data-pad="5">\u25bc</button></div>' +
      '<div class="fire"><button data-pad="3" data-on="console">START</button><button data-pad="8" data-on="console">A</button><button data-pad="1027" data-on="c64">STOP</button><button data-pad="1032" data-on="c64">SPACE</button><button data-pad="0">FIRE</button></div></div>';
    document.body.append(box);
    let label = '';
    const place = () => { const [x, y, w, h] = player.stage(); Object.assign(box.style, { left: x + 'px', top: y + 'px', width: w + 'px', height: h + 'px' }); };
    const show = () => { const next = busy ? 'LOADING' : match && !running ? 'PLAY GAME' : ''; if (next !== label) player.offer(label = next, start); };
    let match = null, running = null, resume = false, busy = false;
    const close = () => { if (!running) return; menu(false); running.stop(); running = null; api.running = null; box.classList.remove('on', 'large'); show(); if (resume) player.play(true); };
    // The panel for the keys. The game waits while it is open.
    const panel = box.querySelector('.keys'), KEYNAME = { ArrowUp: '\u2191', ArrowDown: '\u2193', ArrowLeft: '\u2190', ArrowRight: '\u2192' };
    let asked = null, before = new Set(), letters = null;
    navigator.keyboard?.getLayoutMap?.().then((map) => { letters = map; }, () => {});
    const called = (what) => KEYNAME[what] || letters?.get(what)?.toUpperCase() || what.replace(/^(Key|Digit)/, '').replace(/([a-z])([A-Z])/g, '$1 $2')
      .replace(/^2\.(.*)$/, (_, rest) => '2nd: ' + called(rest)).replace(/^b(\d+)$/, (_, n) => 'Button ' + (+n + 1)).replace(/^a(\d+)([-+])$/, (_, n, way) => 'Axis ' + (+n + 1) + ' ' + way);
    const list = () => {
      const kind = running.kind, line = (pad, by) => {
        const b = document.createElement('button'), names = Object.keys(chosen[kind][by]).filter((k) => chosen[kind][by][k] === pad).map(called);
        const mine = asked && asked.pad === pad && asked.by === by;
        b.textContent = mine ? (by === 'key' ? 'Press a key' : 'Press a button') : names.join(', ') || '\u2013';
        b.classList.toggle('on', !!mine);
        b.dataset.ask = by + ' ' + pad;
        return b;
      };
      const text = (tag, t) => { const e = document.createElement(tag); e.textContent = t; return e; };
      const sets = document.createElement('div'), foot = document.createElement('div');
      sets.className = 'sets'; foot.className = 'foot';
      for (const [title, rows] of CONTROLS[kind]) {
        if (running.system === 'gb' && rows[0][0] >= 100) continue;
        const grid = document.createElement('div');
        grid.append(text('i', title), text('i', 'Keyboard'), text('i', 'Gamepad'));
        for (const [pad, name] of rows) grid.append(text('b', name), line(pad, 'key'), line(pad, 'stick'));
        sets.append(grid);
      }
      for (const [what, name] of [['usual', 'RESET'], ['keys', 'DONE']]) { const b = text('button', name); b.dataset.do = what; foot.append(b); }
      panel.replaceChildren(sets, text('p', kind === 'c64' ? 'Click a field, then press what you want. Letters and digits type by themselves, unless they are chosen here. SWAP JOY exchanges the joysticks.' : 'Click a field, then press what you want.'), foot);
    };
    const relist = () => { const at = panel.scrollTop; list(); panel.scrollTop = at; };
    const menu = (on) => {
      if (!running || running.menu === on) return;
      running.menu = on; asked = null;
      if (on) { running.release(); list(); requestAnimationFrame(listen); }
      box.classList.toggle('choosing', on);
      box.querySelector('header [data-do=keys]').classList.toggle('on', on);
    };
    const answer = (what) => {
      const map = chosen[running.kind][asked.by];
      for (const k in map) if (map[k] === asked.pad) delete map[k];
      map[what] = asked.pad;                     // and no longer what it was
      asked = null; keep(); relist();
    };
    const listen = () => {                       // gamepads do not call, they have to be asked
      if (!running?.menu) return;
      requestAnimationFrame(listen);
      const now = sticks(), fresh = [...now].find((w) => !before.has(w));
      before = now;
      if (fresh && asked?.by === 'stick') answer(fresh);
    };
    const start = async () => {
      if (!match || running || busy) return;
      busy = true; show(); resume = player.playing(); player.play(false);
      try {
        player.audio.resume();
        const old = box.querySelector('canvas'), fresh = document.createElement('canvas');
        old.replaceWith(fresh);
        running = api.running = await play(match, fresh, player.audio);
        box.querySelector('b').textContent = match.title;
        place(); box.classList.add('on');
        box.dataset.kind = running.kind;
        box.querySelectorAll('header .on').forEach((b) => b.classList.remove('on'));
      } catch (e) { api.error = e.message; if (resume) player.play(true); }
      busy = false; show();
    };
    box.addEventListener('click', (e) => {
      const what = e.target.dataset.do, ask = e.target.dataset.ask;
      if (ask && running) { const [by, pad] = ask.split(' '); asked = { by, pad: +pad }; before = sticks(); relist(); }
      else if (what === 'keys' && running) menu(!running.menu);
      else if (what === 'swap' && running) { running.swap(); e.target.classList.toggle('on', running.swapped); }
      else if (what === 'usual' && running) { chosen[running.kind] = structuredClone(USUAL[running.kind]); asked = null; keep(); list(); }
      else if (what === 'close') close();
      else if (what === 'large') box.classList.toggle('large');
      else if (what === 'pause' && running) { running.paused = !running.paused; e.target.classList.toggle('on', running.paused); }
      else if (what === 'fast' && running) { running.fast = !running.fast; e.target.classList.toggle('on', running.fast); }
      e.target.blur?.();
    });
    for (const [type, down] of [['pointerdown', 1], ['pointerup', 0], ['pointercancel', 0], ['pointerleave', 0]])
      box.querySelectorAll('[data-pad]').forEach((b) => b.addEventListener(type, (e) => { e.preventDefault(); running?.press(+b.dataset.pad, down); }));
    addEventListener('keydown', (e) => {
      if (!running) return;
      if (running.menu) {
        e.stopImmediatePropagation(); e.preventDefault();
        if (e.key === 'Escape' && !(asked?.by === 'key' && running.kind === 'c64')) { if (asked) { asked = null; relist(); } else menu(false); } else if (asked?.by === 'key' && e.code && !e.repeat) answer(e.code);
      } else if (e.key === 'Escape' && running.kind !== 'c64') { e.stopImmediatePropagation(); close(); }
    }, true);
    const look = () => {
      const file = player.file(), dot = file.lastIndexOf('.'), system = SYSTEM[file.slice(dot + 1).toLowerCase()];
      match = null;
      for (const name of system ? [player.title(), file.slice(0, dot)] : []) {
        const t = plain(name);
        if (!match && t.length > 2) match = shelf.get(system + ' ' + t) || null;
      }
      show();
      if (running) place();
    };
    setInterval(look, 400); look();
    const api = { start, close, running: null, error: '', get offered() { return label; } };
    return api;
  }
  return { play, offer };
})();
