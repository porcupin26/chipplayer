// Starts a threaded module whose data was taken out by lower.py: writes the data into the memory, then instantiates.
function startWasm(create, name, options) {
  function get(url) { return new Promise(function (ok, no) { var x = new XMLHttpRequest(); x.open('GET', url); x.responseType = 'arraybuffer'; x.onload = function () { x.response && x.response.byteLength ? ok(x.response) : no(new Error('cannot read ' + url)); }; x.onerror = function () { no(new Error('cannot read ' + url)); }; x.send(); }); }
  return Promise.all([get(name + '.wasm'), get(name + '.data')]).then(function (files) {
    var pages = 4096, memory = new WebAssembly.Memory({ initial: pages, maximum: pages, shared: true }), bytes = new Uint8Array(memory.buffer), v = new DataView(files[1]);
    for (var at = 0; at < files[1].byteLength;) { var to = v.getUint32(at, true), n = v.getUint32(at + 4, true); bytes.set(new Uint8Array(files[1], at + 8, n), to); at += 8 + n; }
    options.wasmMemory = memory;
    options.instantiateWasm = function (imports, done) { WebAssembly.instantiate(files[0], imports).then(function (r) { done(r.instance, r.module); }, function (e) { options.onAbort && options.onAbort(e); }); return {}; };
    return create(options);
  });
}
