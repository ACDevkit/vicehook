// Native names inside vh.native("...") for Lua and JavaScript: what's typed so far, and the natives that match it.
'use strict';

// The part of a native's name typed so far when the cursor (COL, in LINE) is inside the first string of a vh.native
// call, else null.
function nativePrefix(line, col) {
  const before = line.slice(0, col);
  const m = /vh\.native\(\s*(["'])([A-Za-z0-9_:]*)$/.exec(before);
  return m ? m[2] : null;
}

// The natives whose "NAMESPACE::NAME" has PREFIX, those that start with it first; at most MAX
function matches(natives, prefix, max = 200) {
  const p = prefix.toUpperCase();
  const starts = [], within = [];
  for (const n of natives) {
    const name = n.n.toUpperCase(), bare = name.slice(name.indexOf('::') + 2);
    if (name.startsWith(p) || bare.startsWith(p)) starts.push(n);
    else if (p.length >= 3 && name.includes(p)) within.push(n);
    if (starts.length >= max) break;
  }
  return starts.concat(within).slice(0, max);
}

// What the completion list shows for native N
function describe(n) {
  return { label: n.n, detail: `${n.r} (${n.p || 'no arguments'})`, doc: `${n.id}${n.s ? ', name ' + n.s : ''}` };
}

module.exports = { nativePrefix, matches, describe };
