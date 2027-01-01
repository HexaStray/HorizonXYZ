// HorizonXYZ as a web worker. Keep horizonxyz.wasm next to this file.
//
//   const engine = new Worker('horizonxyz.js');
//   engine.onmessage = e => console.log(e.data);
//   engine.postMessage('uci');
//   engine.postMessage('position startpos moves e2e4');
//   engine.postMessage('go movetime 1000');
//
// A search can't be interrupted from outside, so give it a time, a depth or a number of nodes.
const text = new TextEncoder(), decode = new TextDecoder(), early = [];
let run = line => early.push(line), mem;
onmessage = e => { for (const line of String(e.data).split('\n')) if (line.trim()) run(line.trim()); };

const no = () => 8; // there are no files in here
fetch(new URL('horizonxyz.wasm', self.location.href)).then(r => r.arrayBuffer()).then(b => WebAssembly.instantiate(b, {
  page: { say: (p, n) => postMessage(decode.decode(new Uint8Array(mem.buffer, p, n))) },
  wasi_snapshot_preview1: {
    clock_time_get: (_, __, p) => { new DataView(mem.buffer).setBigUint64(p, BigInt(Math.round(performance.now() * 1e6)), true); return 0; },
    fd_write: () => 0, fd_close: () => 0, fd_seek: no, fd_read: no, fd_fdstat_get: no, fd_fdstat_set_flags: no, fd_prestat_get: no, fd_prestat_dir_name: no, path_open: no, proc_exit: () => close()
  }
})).then(({ instance: { exports } }) => {
  mem = exports.memory;
  exports._initialize();
  exports.start();
  run = line => { new Uint8Array(mem.buffer, exports.buffer(), 16384).set(text.encode(line.slice(0, 16000) + '\0')); exports.command(); };
  early.forEach(line => run(line));
});
