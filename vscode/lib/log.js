// Follows ViceHook.log: each new line, as it's written, goes to ONLINE. Returns a function that stops it.
'use strict';
const fs = require('fs');

function follow(path, onLine, { every = 500, fromStart = false } = {}) {
  let at = 0, rest = '';
  try { at = fromStart ? 0 : fs.statSync(path).size; } catch { at = 0; }
  const tick = () => {
    let size;
    try { size = fs.statSync(path).size; } catch { return; }
    if (size < at) at = 0;  // a new game started the log again
    if (size === at) return;
    const fd = fs.openSync(path, 'r');
    try {
      const buf = Buffer.alloc(size - at);
      fs.readSync(fd, buf, 0, buf.length, at);
      at = size;
      const text = rest + buf.toString('utf8');
      const lines = text.split(/\r?\n/);
      rest = lines.pop();
      for (const l of lines) onLine(l);
    } finally { fs.closeSync(fd); }
  };
  const id = setInterval(tick, every);
  tick();
  return () => clearInterval(id);
}

module.exports = { follow };
