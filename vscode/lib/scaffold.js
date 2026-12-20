// The files of a new mod: a Lua mod (scripts\ID\main.lua and manifest.ini, from ViceHook's Lua template) or a
// JavaScript script (js\NAME.js, from the spawn-car example). Paths are relative to the mods folder.
'use strict';
const fs = require('fs');
const path = require('path');

const here = path.join(__dirname, '..', 'templates');

function idOf(name) {
  return name.trim().toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '');
}

function files(kind, name) {
  const id = idOf(name);
  if (!id) throw new Error('a name with a letter or a digit');
  if (kind === 'lua') {
    const main = fs.readFileSync(path.join(here, 'lua', 'main.lua'), 'utf8');
    const manifest = fs.readFileSync(path.join(here, 'lua', 'manifest.ini'), 'utf8').replace(/^id\s*=.*$/m, `id = ${id}`).replace(/^name\s*=.*$/m, `name = ${name.trim()}`);
    return { [path.join('scripts', id, 'main.lua')]: main, [path.join('scripts', id, 'manifest.ini')]: manifest };
  }
  if (kind === 'js') return { [path.join('js', id + '.js')]: fs.readFileSync(path.join(here, 'js', 'spawn-car.js'), 'utf8') };
  throw new Error('a new mod is lua or js');
}

// Writes FILES under ROOT; refuses to write over a file that's there
function write(root, files) {
  for (const rel of Object.keys(files)) if (fs.existsSync(path.join(root, rel))) throw new Error(rel + ' is already there');
  for (const [rel, text] of Object.entries(files)) {
    fs.mkdirSync(path.dirname(path.join(root, rel)), { recursive: true });
    fs.writeFileSync(path.join(root, rel), text);
  }
  return Object.keys(files).map((rel) => path.join(root, rel));
}

// A new mod in the game's mods folder ROOT: its files, then for a Lua mod a reload of the plugins through SEND (the
// pipe), as a new mod folder loads only then; a .js script ViceJS picks up by itself. The files written.
async function create(kind, name, root, send) {
  const written = write(root, files(kind, name));
  if (kind === 'lua' && send) await send('reload');
  return written;
}

module.exports = { idOf, files, write, create };
