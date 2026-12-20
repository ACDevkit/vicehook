// E4 in the game, through the extension's own parts (what its commands call): a new Lua mod from the scaffold loads,
// an edit to it saved from the editor reloads it, the log panel's follower sees both, and Run Lua runs in it.
// Needs a running game with ViceLua or ViceMenu and [pipe] on = 1: node vscode/test/live.js
'use strict';
const fs = require('fs');
const path = require('path');
const pipe = require('../lib/pipe');
const { follow } = require('../lib/log');
const scaffold = require('../lib/scaffold');

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let failed = 0;
function check(what, ok, detail) { console.log((ok ? 'pass ' : 'FAIL ') + what + (detail ? ' (' + detail + ')' : '')); if (!ok) failed++; }

(async () => {
  const w = await pipe.where();
  check('where: the mods folder and the log', !!(w.mods && w.log), JSON.stringify(w));
  const seen = [];
  const stop = follow(w.log, (l) => seen.push(l), { every: 200 });
  const waitFor = async (re, ms) => {
    for (const end = Date.now() + ms; Date.now() < end; await sleep(200)) { const l = seen.find((x) => re.test(x)); if (l) return l; }
    return null;
  };
  const id = 'vscode-check-' + process.pid;
  const written = await scaffold.create('lua', id, w.mods, (l) => pipe.send(l));
  const main = written.find((f) => f.endsWith('main.lua'));
  const loaded = await pipe.lua('return vh.mod and vh.mod.name', id).catch((e) => ({ lines: [e.message] }));
  let ran = null;
  for (let i = 0; i < 20 && !(ran && ran.ok && ran.lines.join(' ').includes(id)); i++) {
    await sleep(500);
    ran = await pipe.lua('return vh.mod.name', id).catch((e) => ({ ok: false, lines: [e.message] }));
  }
  check('a new Lua mod from New Lua mod loads in the game', ran && ran.ok && ran.lines.join(' ').includes(id), (ran ? ran.lines.join(' | ') : '') + '; first try: ' + (loaded.lines || []).join(' '));

  fs.appendFileSync(main, '\nprint("' + id + ': edited in the editor")\n');
  const reloaded = await waitFor(new RegExp('Lua mod ' + id + ' reloaded'), 15000);
  const printed = await waitFor(new RegExp(id + ': edited in the editor'), 15000);
  check('saving an edit reloads the mod, and the log panel shows the reload and its print', !!(reloaded && printed),
    (reloaded || 'no reload line') + ' | ' + (printed || 'no print'));

  const r = await pipe.lua('local n = 0 for i = 1, 10 do n = n + i end return n, vh.mod.name', id);
  check('Run Lua in the game: the code runs in the mod and its result comes back', r.ok && r.lines.join(' ').includes('55'), r.lines.join(' | '));

  stop();
  fs.rmSync(path.join(w.mods, 'scripts', id), { recursive: true, force: true });
  console.log(failed ? `FAIL: ${failed} failed` : 'PASS');
  process.exit(failed ? 1 : 0);
})().catch((e) => { console.log('FAIL ' + e.message); process.exit(1); });
