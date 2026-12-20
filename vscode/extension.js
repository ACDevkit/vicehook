// ViceHook for VS Code: native names inside vh.native("..."), the game's log beside your code, and the console and Lua
// through ViceHook's control pipe. A Lua mod or a .js script reloads by itself when you save it; the log shows it.
'use strict';
const vscode = require('vscode');
const path = require('path');
const pipe = require('./lib/pipe');
const { follow } = require('./lib/log');
const complete = require('./lib/complete');
const scaffold = require('./lib/scaffold');

let natives = null, out = null, stopLog = null;

function channel() {
  if (!out) out = vscode.window.createOutputChannel('ViceHook');
  return out;
}

async function showErrors(fn) {
  try { return await fn(); } catch (e) { vscode.window.showErrorMessage('ViceHook: ' + e.message); return undefined; }
}

function say(r) {
  const c = channel();
  for (const l of r.lines || []) c.appendLine(l);
  c.show(true);
  return r;
}

// The game's log in the ViceHook panel, from now on
async function showLog() {
  const w = await pipe.where();
  if (!w.log) throw new Error("the pipe didn't say where ViceHook.log is");
  if (stopLog) stopLog();
  channel().appendLine('-- ' + w.log);
  stopLog = follow(w.log, (l) => channel().appendLine(l));
  channel().show(true);
}

async function runLua() {
  const ed = vscode.window.activeTextEditor;
  if (!ed) throw new Error('open a .lua file first');
  const code = ed.selection.isEmpty ? ed.document.getText() : ed.document.getText(ed.selection);
  const mod = await vscode.window.showInputBox({ prompt: "Run it in a loaded mod's environment: the mod's id (empty: a fresh sandbox)" });
  if (mod === undefined) return;
  say(await pipe.lua(code, mod.trim() || null));
}

async function consoleLine() {
  const line = await vscode.window.showInputBox({ prompt: 'A line for ViceHook\'s console ("help" lists them)' });
  if (line) say(await pipe.send(line));
}

async function newMod(kind) {
  const name = await vscode.window.showInputBox({ prompt: kind === 'lua' ? 'The new Lua mod\'s name' : 'The new script\'s name' });
  if (!name) return;
  const w = await pipe.where().catch(() => ({}));
  let root = w.mods;
  if (!root) {
    const pick = await vscode.window.showOpenDialog({ canSelectFolders: true, openLabel: 'The mods folder (beside ViceHook.dll)' });
    if (!pick) return;
    root = pick[0].fsPath;
  }
  const written = await scaffold.create(kind, name, root, w.mods ? (l) => pipe.send(l) : null);
  const doc = await vscode.workspace.openTextDocument(written.find((f) => /\.(lua|js)$/.test(f)));
  await vscode.window.showTextDocument(doc);
  channel().appendLine('made ' + written.join(', ') + (kind === 'lua' ? (w.mods ? ': the plugins reload, so it loads now' : ': it loads at the next start') : ': ViceJS loads it now'));
}

function provider(document, position) {
  const prefix = complete.nativePrefix(document.lineAt(position.line).text, position.character);
  if (prefix === null) return undefined;
  if (!natives) natives = require('./natives.json');
  const start = position.translate(0, -prefix.length);
  return complete.matches(natives, prefix).map((n) => {
    const d = complete.describe(n);
    const item = new vscode.CompletionItem(d.label, vscode.CompletionItemKind.Function);
    item.detail = d.detail;
    item.documentation = d.doc;
    item.range = new vscode.Range(start, position);
    return item;
  });
}

function activate(context) {
  const cmd = (id, fn) => context.subscriptions.push(vscode.commands.registerCommand(id, () => showErrors(fn)));
  cmd('vicehook.showLog', showLog);
  cmd('vicehook.runLua', runLua);
  cmd('vicehook.console', consoleLine);
  cmd('vicehook.reloadPlugins', async () => say(await pipe.send('reload')));
  cmd('vicehook.newLuaMod', () => newMod('lua'));
  cmd('vicehook.newJsScript', () => newMod('js'));
  context.subscriptions.push(vscode.languages.registerCompletionItemProvider(['lua', 'javascript', 'typescript'], { provideCompletionItems: provider }, '"', "'", ':'));
  context.subscriptions.push({ dispose: () => stopLog && stopLog() });
}

function deactivate() { if (stopLog) stopLog(); }

module.exports = { activate, deactivate };
