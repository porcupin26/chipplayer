// Copies from the ring that the player's own thread fills. Runs in an audio worklet.
registerProcessor('chip', class extends AudioWorkletProcessor {
  constructor() {
    super();
    this.port.onmessage = ({ data: d }) => {
      this.head = new Uint32Array(d.memory, d.at, 2);
      this.ring = new Float32Array(d.memory, d.at + 8, 2 * d.size);
      this.mask = d.size - 1;
    };
  }
  process(inputs, outputs) {
    const [left, right] = outputs[0], n = left.length;
    if (!this.head) return true;
    let at = Atomics.load(this.head, 1);
    if (((Atomics.load(this.head, 0) - at) | 0) < n) return true;
    for (let i = 0; i < n; ++i, ++at) {
      const k = 2 * (at & this.mask);
      left[i] = this.ring[k];
      if (right) right[i] = this.ring[k + 1];
    }
    Atomics.store(this.head, 1, at >>> 0);
    return true;
  }
});
