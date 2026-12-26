// The page around the player: picture, sound, remote control. Written for the browser engine of 2020 TVs, Chromium 69.
(function () {
  'use strict';
  var WIDTH = 1280, HEIGHT = 720, AHEAD = 3072;      // pixels drawn, which the TV enlarges; frames of sound kept ready
  var KEYS = { 13: 0, 37: 4, 39: 5, 38: 6, 40: 7, 417: 'forward', 412: 'back', 415: 'play', 19: 'pause', 413: 'pause', 10252: 3, 10233: 10, 10232: 11, 427: 10, 428: 11 };
  var canvas = document.getElementById('screen'), note = document.getElementById('note'), input = document.getElementById('field');
  var player, memory, texture, gl, pixels, typing = false, first = true;

  function show(text) { note.textContent = text; note.style.display = text ? 'block' : 'none'; }
  window.addEventListener('error', function (e) { if (first) show('ChipPlayer could not start: ' + e.message); });
  window.addEventListener('unhandledrejection', function (e) { if (first) show('ChipPlayer could not start: ' + e.reason); });

  function openGl() {
    gl = canvas.getContext('webgl', { alpha: false, antialias: false, depth: false });
    var shader = function (type, text) { var s = gl.createShader(type); gl.shaderSource(s, text); gl.compileShader(s); return s; }, p = gl.createProgram();
    gl.attachShader(p, shader(gl.VERTEX_SHADER, 'attribute vec2 a;varying vec2 v;void main(){v=vec2(a.x,1.-a.y);gl_Position=vec4(a*2.-1.,0.,1.);}'));
    gl.attachShader(p, shader(gl.FRAGMENT_SHADER, 'precision mediump float;varying vec2 v;uniform sampler2D t;void main(){gl_FragColor=vec4(texture2D(t,v).bgr,1.);}'));
    gl.linkProgram(p);
    gl.useProgram(p);
    gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
    gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([0, 0, 1, 0, 0, 1, 1, 1]), gl.STATIC_DRAW);
    var a = gl.getAttribLocation(p, 'a');
    gl.enableVertexAttribArray(a);
    gl.vertexAttribPointer(a, 2, gl.FLOAT, false, 0, 0);
    texture = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, texture);
    [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T].forEach(function (w) { gl.texParameteri(gl.TEXTURE_2D, w, gl.CLAMP_TO_EDGE); });
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, WIDTH, HEIGHT, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
    gl.viewport(0, 0, canvas.width, canvas.height);
    pixels = new Uint8Array(WIDTH * HEIGHT * 4);     // WebGL takes no shared memory
  }

  // Copies from the ring that the player's own thread fills. Runs in an audio worklet.
  function worklet() {
    registerProcessor('chip', class extends AudioWorkletProcessor {
      constructor() { super(); this.port.onmessage = (e) => { const d = e.data; this.head = new Uint32Array(d.memory, d.at, 2); this.ring = new Float32Array(d.memory, d.at + 8, 2 * d.size); this.size = d.size; this.port.postMessage('ready'); }; }
      process(inputs, outputs) {
        const out = outputs[0], n = out[0].length;
        if (!this.head) return true;
        let at = Atomics.load(this.head, 1);
        if (((Atomics.load(this.head, 0) - at) | 0) < n) return true;
        for (let i = 0; i < n; ++i, ++at) { const k = 2 * (at & (this.size - 1)); out[0][i] = this.ring[k]; out[1][i] = this.ring[k + 1]; }
        Atomics.store(this.head, 1, at >>> 0);
        return true;
      }
    });
  }
  function startSound(audio, at) {
    var ready = false, plain = function () {         // the old way, on the page's own thread
      if (ready) return;
      ready = true;
      var head = new Uint32Array(memory.buffer, at, 2), size = 1 << 14, ring = new Float32Array(memory.buffer, at + 8, 2 * size), node = audio.createScriptProcessor(2048, 0, 2);
      node.onaudioprocess = function (e) {
        var l = e.outputBuffer.getChannelData(0), r = e.outputBuffer.getChannelData(1), from = Atomics.load(head, 1), i;
        if (((Atomics.load(head, 0) - from) | 0) < l.length) { l.fill(0); r.fill(0); return; }
        for (i = 0; i < l.length; ++i, ++from) { var k = 2 * (from & (size - 1)); l[i] = ring[k]; r[i] = ring[k + 1]; }
        Atomics.store(head, 1, from >>> 0);
      };
      node.connect(audio.destination);
      window.keepNode = node;                        // or it would be collected
    };
    if (!audio.audioWorklet) { plain(); return; }
    audio.audioWorklet.addModule(URL.createObjectURL(new Blob(['(' + worklet + ')()'], { type: 'application/javascript' }))).then(function () {
      var node = new AudioWorkletNode(audio, 'chip', { numberOfInputs: 0, outputChannelCount: [2] });
      node.port.onmessage = function () { ready = true; };
      node.port.postMessage({ memory: memory.buffer, at: at, size: 1 << 14 });
      node.connect(audio.destination);
      window.keepNode = node;
      setTimeout(function () { if (!ready) { node.disconnect(); plain(); } }, 1500);
    }).catch(plain);
  }

  var page = {
    kept: function () { return localStorage.getItem('settings') || ''; },
    keptMine: function () { return localStorage.getItem('mine') || ''; },
    keepMine: function (text) { try { localStorage.setItem('mine', text); } catch (e) { /* full, or not allowed */ } },
    keep: function (text) { try { localStorage.setItem('settings', text); } catch (e) { /* full, or not allowed */ } },
    typing: function (on, text, secret) {
      if (!on) { if (typing) { typing = false; input.blur(); input.parentNode.style.display = 'none'; } return; }
      typing = true;
      input.type = secret ? 'password' : 'text';
      input.value = text;
      input.parentNode.style.display = 'block';
      input.focus();
    }
  };
  function typed(done) {
    if (!typing) return;
    typing = false;
    input.blur();
    input.parentNode.style.display = 'none';
    player.ccall('app_text', null, ['string', 'number'], [input.value, done ? 1 : 0]);
  }

  document.addEventListener('keydown', function (e) {
    if (!player) return;
    if (typing) {
      if (e.keyCode === 13 || e.keyCode === 65376) typed(true);
      else if (e.keyCode === 10009 || e.keyCode === 65385 || e.keyCode === 27) typed(false);
      else return;
      e.preventDefault();
      return;
    }
    var k = KEYS[e.keyCode];
    if (e.keyCode === 10009 || e.keyCode === 27) {
      if (!player._app_key(-1)) { player._app_save(); if (window.tizen) tizen.application.getCurrentApplication().exit(); }
    } else if (k === 'play') player._app_play(1);
    else if (k === 'pause') player._app_play(0);
    else if (k === 'forward') player._app_seek(10);
    else if (k === 'back') player._app_seek(-10);
    else if (k !== undefined) player._app_key(k);
    else return;
    e.preventDefault();
  });
  if (window.tizen && tizen.tvinputdevice)
    ['MediaPlayPause', 'MediaPlay', 'MediaPause', 'MediaStop', 'MediaFastForward', 'MediaRewind', 'MediaTrackPrevious', 'MediaTrackNext', 'ChannelUp', 'ChannelDown'].forEach(function (k) {
      try { tizen.tvinputdevice.registerKey(k); } catch (e) { /* this remote has no such key */ }
    });

  var last = 0;
  function frame() {
    requestAnimationFrame(frame);
    var now = performance.now();
    if (document.hidden || now - last < 28) return;   // about 30 pictures a second at most
    last = now;
    var at = player._app_frame(now / 1000);
    if (!at) return;
    pixels.set(new Uint8Array(memory.buffer, at, pixels.length));
    gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, WIDTH, HEIGHT, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
    if (first) { first = false; show(''); }
  }

  document.addEventListener('visibilitychange', function () { if (player && document.hidden) { player._app_play(0); player._app_save(); } });

  var audio = new (window.AudioContext || window.webkitAudioContext)({ latencyHint: 'playback' });
  startWasm(window.ChipPlayer, 'chipplayer', { page: page }).then(function (m) {
    player = m;
    memory = m.wasmMemory;
    openGl();
    var ring = m._app_start(WIDTH, HEIGHT, 1, audio.sampleRate, AHEAD);
    startSound(audio, ring);
    if (audio.state !== 'running') audio.resume();
    setInterval(function () { m._app_save(); }, 15000);
    requestAnimationFrame(frame);
    if (window.onPlayer) window.onPlayer(m, audio);
  }).catch(function (e) { show('ChipPlayer could not start: ' + e); });
})();
