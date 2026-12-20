// The game's control pipe (docs/CONSOLE.md, "Control pipe"): one console line out, one line of JSON back,
// {"ok":true,"lines":[...]}. ViceHook.ini needs [pipe] on = 1.
'use strict';
const net = require('net');

const PIPE = '\\\\.\\pipe\\ViceHook';

// The pipe takes one client at a time and opens again a moment after each: a busy or missing pipe is tried again
// for up to RETRY ms before it's an error.
async function send(line, opts = {}) {
  const { retry = 3000 } = opts;
  for (const end = Date.now() + retry; ; await new Promise((r) => setTimeout(r, 100))) {
    try { return await sendOnce(line, opts); } catch (e) {
      if (!/ENOENT|EBUSY|isn't running/.test(e.code || e.message) || Date.now() >= end) throw e;
    }
  }
}

function sendOnce(line, { name = PIPE, timeout = 15000 } = {}) {
  return new Promise((resolve, reject) => {
    if (/[\r\n]/.test(line)) return reject(new Error('one line at a time: the pipe takes a line per command'));
    let got = '';
    const sock = net.connect(name);
    const timer = setTimeout(() => { sock.destroy(); reject(new Error(`no answer from the game in ${timeout / 1000} s`)); }, timeout);
    sock.setEncoding('utf8');
    sock.on('connect', () => sock.write(line + '\n'));
    sock.on('data', (d) => {
      got += d;
      const nl = got.indexOf('\n');
      if (nl < 0) return;
      clearTimeout(timer);
      sock.end();
      try { resolve(JSON.parse(got.slice(0, nl))); } catch (e) { reject(new Error('not JSON from the pipe: ' + got.slice(0, 200))); }
    });
    sock.on('error', (e) => {
      clearTimeout(timer);
      if (e.code === 'ENOENT') { const n = new Error("the game isn't running with ViceHook, or ViceHook.ini has no [pipe] on = 1"); n.code = 'ENOENT'; return reject(n); }
      reject(e);
    });
  });
}

// Lua code of any length as one pipe line, in a fresh sandbox or in loaded mod MOD's environment
function lua(code, mod, opts) {
  return send('lua ' + (mod ? '@' + mod + ' ' : '') + 'b64:' + Buffer.from(code, 'utf8').toString('base64'), opts);
}

// The mods folder and ViceHook.log's path, from the console's "where"
async function where(opts) {
  const r = await send('where', opts);
  const out = {};
  for (const l of r.lines || []) {
    const m = /^(mods|log)[^:]*:\s*(.+)$/i.exec(l);
    if (m) out[m[1].toLowerCase()] = m[2].trim();
  }
  return out;
}

module.exports = { PIPE, send, lua, where };
