// Plays what an emulator on the page sends, see game.js. Runs in an audio worklet.
registerProcessor('game', class extends AudioWorkletProcessor {
  constructor() {
    super();
    this.waiting = []; this.at = 0; this.have = 0; this.dry = 0; this.began = false;
    this.port.onmessage = ({ data }) => { this.waiting.push(data); this.have += data.length / 2; if (this.have > 2400) this.began = true; };
  }
  process(inputs, [[left, right]]) {
    for (let n = 0; this.began && n < left.length; ++n) {
      if (!this.waiting.length) { ++this.dry; this.began = false; break; } // it goes on when there is some in store again
      const b = this.waiting[0];
      left[n] = b[this.at];
      if (right) right[n] = b[this.at + 1];
      this.at += 2; --this.have;
      if (this.at >= b.length) { this.waiting.shift(); this.at = 0; }
    }
    this.port.postMessage([this.have, this.dry]);
    return true;
  }
});
