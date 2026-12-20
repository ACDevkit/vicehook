// Inside VS Code's extension host (code --extensionDevelopmentPath=vscode --extensionTestsPath=vscode/test/host.js):
// the extension starts, its commands are there, and vh.native("...") in a Lua file lists natives. With a game running
// (VICEHOOK_LIVE=1), Show the game's log works against it. Writes its lines to VICEHOOK_HOST_OUT.
'use strict';
const vscode = require('vscode');
const fs = require('fs');

async function run() {
  const lines = [];
  let failed = 0;
  const check = (what, ok, detail) => { lines.push((ok ? 'pass ' : 'FAIL ') + what + (detail ? ' (' + detail + ')' : '')); if (!ok) failed++; };
  try {
    const doc = await vscode.workspace.openTextDocument({ language: 'lua', content: 'local me = vh.native("PLAYER::PLAYER_PED' });
    await vscode.window.showTextDocument(doc);
    const ext = vscode.extensions.getExtension('vicehook.vicehook');
    if (ext && !ext.isActive) await ext.activate();
    check('the extension starts on a Lua file', !!(ext && ext.isActive));
    const all = await vscode.commands.getCommands(true);
    const mine = ['vicehook.showLog', 'vicehook.runLua', 'vicehook.console', 'vicehook.reloadPlugins', 'vicehook.newLuaMod', 'vicehook.newJsScript'];
    check('its six commands are there', mine.every((c) => all.includes(c)), mine.filter((c) => !all.includes(c)).join(', '));
    const end = new vscode.Position(0, doc.lineAt(0).text.length);
    const list = await vscode.commands.executeCommand('vscode.executeCompletionItemProvider', doc.uri, end);
    const names = list.items.map((i) => (typeof i.label === 'string' ? i.label : i.label.label));
    check('vh.native("PLAYER::PLAYER_PED in a Lua file lists PLAYER::PLAYER_PED_ID', names.includes('PLAYER::PLAYER_PED_ID'), names.slice(0, 3).join(', '));
    if (process.env.VICEHOOK_LIVE) {
      let error = null;
      const sub = vscode.window.showErrorMessage;
      vscode.window.showErrorMessage = (m) => { error = m; return Promise.resolve(undefined); };
      await vscode.commands.executeCommand('vicehook.showLog');
      vscode.window.showErrorMessage = sub;
      check('Show the game\'s log follows the running game\'s ViceHook.log', !error, error || 'no error');
    }
  } catch (e) {
    check('the host test ran', false, e.message);
  }
  lines.push(failed ? `FAIL: ${failed} failed` : 'PASS');
  if (process.env.VICEHOOK_HOST_OUT) fs.writeFileSync(process.env.VICEHOOK_HOST_OUT, lines.join('\n') + '\n');
  if (failed) throw new Error(lines.join('\n'));
}

module.exports = { run };
