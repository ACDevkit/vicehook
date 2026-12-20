// Offline checks of the extension's parts, with a stand-in for the game's pipe: node vscode/test/test.js
'use strict';
const assert = require('assert');
const fs = require('fs');
const net = require('net');
const os = require('os');
const path = require('path');
const pipe = require('../lib/pipe');
const { follow } = require('../lib/log');
const complete = require('../lib/complete');
const scaffold = require('../lib/scaffold');

let failed = 0;
async function check(what, fn) {
  try { await fn(); console.log('pass ' + what); } catch (e) { failed++; console.log('FAIL ' + what + ': ' + e.message); }
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

(async () => {
  const name = '\\\\.\\pipe\\ViceHook-vscode-test-' + process.pid;
  const got = [];
  const server = net.createServer((s) => {
    let buf = '';
    s.on('data', (d) => {
      buf += d;
      if (!buf.includes('\n')) return;
      const line = buf.split('\n')[0];
      got.push(line);
      if (line === 'where') s.end(JSON.stringify({ ok: true, lines: ['mods folder: C:\\game\\mods', 'log: C:\\game\\mods\\ViceHook.log'] }) + '\n');
      else if (line === 'silent') { /* never answers */ }
      else s.end(JSON.stringify({ ok: true, lines: ['echo ' + line] }) + '\n');
    });
  });
  await new Promise((r) => server.listen(name, r));

  await check('pipe: a line goes out and its JSON answer comes back', async () => {
    const r = await pipe.send('GET_FRAME_COUNT', { name });
    assert.deepStrictEqual(r, { ok: true, lines: ['echo GET_FRAME_COUNT'] });
  });
  await check('pipe: Lua goes as one line, base64, with @MOD when given', async () => {
    await pipe.lua('local a = 1\nreturn a + 1', 'garage', { name });
    const last = got[got.length - 1];
    assert.ok(last.startsWith('lua @garage b64:'), last);
    assert.strictEqual(Buffer.from(last.slice('lua @garage b64:'.length), 'base64').toString('utf8'), 'local a = 1\nreturn a + 1');
    await pipe.lua('return 2', null, { name });
    assert.ok(got[got.length - 1].startsWith('lua b64:'));
  });
  await check('pipe: where gives the mods folder and the log', async () => {
    assert.deepStrictEqual(await pipe.where({ name }), { mods: 'C:\\game\\mods', log: 'C:\\game\\mods\\ViceHook.log' });
  });
  await check('pipe: a line with a line break is refused, no answer times out, no pipe says why', async () => {
    await assert.rejects(pipe.send('a\nb', { name }), /one line/);
    await assert.rejects(pipe.send('silent', { name, timeout: 300 }), /no answer/);
    await assert.rejects(pipe.send('x', { name: name + '-none' }), /isn't running|ViceHook.ini/);
  });
  server.close();

  await check('completion: the typed part inside vh.native("..."), Lua and JS, and nothing elsewhere', async () => {
    const at = (l) => complete.nativePrefix(l, l.length);  // the cursor at the end of the line
    assert.strictEqual(at('local me = vh.native("PLAYER::PLAY'), 'PLAYER::PLAY');
    assert.strictEqual(at("const c = vh.native('ENTITY::GET_ENTITY_CO"), 'ENTITY::GET_ENTITY_CO');
    assert.strictEqual(at('vh.native("'), '');
    assert.strictEqual(at('vh.native("PLAYER_PED_ID", me'), null);
    assert.strictEqual(at('print("PLAYER::'), null);
  });
  await check('completion: natives.json is every native, and a prefix or bare name finds them', async () => {
    const natives = require('../natives.json');
    assert.ok(natives.length > 6000, String(natives.length));
    const m = complete.matches(natives, 'player::player_ped');
    assert.strictEqual(m[0].n, 'PLAYER::PLAYER_PED_ID');
    assert.strictEqual(complete.matches(natives, 'PLAYER_PED_ID')[0].n, 'PLAYER::PLAYER_PED_ID');
    const d = complete.describe(m[0]);
    assert.ok(/^Entity \(/.test(d.detail) && d.doc.startsWith('0x6471F11FF69D8A77'), JSON.stringify(d));
    assert.ok(complete.matches(natives, '', 50).length === 50);
  });

  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'vh-vscode-'));
  await check('scaffold: a Lua mod gets main.lua and a manifest with its id and name; a JS script one file', async () => {
    const f = scaffold.files('lua', 'My Cool Mod!');
    const keys = Object.keys(f).map((k) => k.replace(/\\/g, '/'));
    assert.deepStrictEqual(keys.sort(), ['scripts/my-cool-mod/main.lua', 'scripts/my-cool-mod/manifest.ini']);
    const ini = f[Object.keys(f).find((k) => k.endsWith('manifest.ini'))];
    assert.ok(/^id = my-cool-mod$/m.test(ini) && /^name = My Cool Mod!$/m.test(ini), ini);
    assert.deepStrictEqual(Object.keys(scaffold.files('js', 'Spawn')).map((k) => k.replace(/\\/g, '/')), ['js/spawn.js']);
    assert.throws(() => scaffold.files('lua', '!!!'), /a name/);
    const written = scaffold.write(tmp, f);
    assert.strictEqual(written.length, 2);
    assert.throws(() => scaffold.write(tmp, f), /already there/);
  });
  await check('scaffold: a new Lua mod reloads the plugins so it loads; a new script doesn\'t', async () => {
    const sent = [];
    await scaffold.create('lua', 'Reload Me', tmp, async (l) => { sent.push(l); });
    await scaffold.create('js', 'Quiet', tmp, async (l) => { sent.push(l); });
    assert.deepStrictEqual(sent, ['reload']);
  });
  await check('log: lines written after it starts reach it, a cut line waits for its end, a restarted log is read from the top', async () => {
    const log = path.join(tmp, 'ViceHook.log');
    fs.writeFileSync(log, 'old line\n');
    const seen = [];
    const stop = follow(log, (l) => seen.push(l), { every: 50 });
    fs.appendFileSync(log, 'one\ntw');
    await sleep(200);
    fs.appendFileSync(log, 'o\n');
    await sleep(200);
    fs.writeFileSync(log, 'new game\n');
    await sleep(200);
    stop();
    assert.deepStrictEqual(seen, ['one', 'two', 'new game']);
  });
  fs.rmSync(tmp, { recursive: true, force: true });

  console.log(failed ? `FAIL: ${failed} failed` : 'PASS');
  process.exit(failed ? 1 : 0);
})();
