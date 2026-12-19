#!/usr/bin/env python3
"""An MCP server for ViceHook and the running game, over ViceHook's control pipe.

    python tools/mcp.py            serve on stdin and stdout (what an MCP client starts)
    python tools/mcp.py selftest   run it against a stand-in for the game

An MCP client (Claude Code, Claude Desktop, an editor) starts it as a command. In Claude Code:

    claude mcp add vicehook -- python C:\\path\\to\\vicehook\\tools\\mcp.py

The game needs ViceHook.ini [pipe] on = 1. Every tool goes through \\\\.\\pipe\\ViceHook, so only programs of your own
Windows user on this PC reach the game. The tools:

    console      any console line (natives, flow, spawn, perf...), the lines it printed
    native       one native by name with its arguments, as the console takes them
    lua          Lua code run in the game's Lua host (ViceLua.asi, or ViceMenu with Lua mods)
    log          the last lines of ViceHook.log, optionally only those with a text
    picture      ViceHook's overlay, the game's presented frame, or the game window, as a PNG
    reload       copy new .asi files into the mods folder and reload the plugins
    run_part     run one part of a test plugin's self-test (ViceHookTest.asi or ViceMenu.asi), as tools/live.py does

Nothing here talks to the network. It uses only Python's standard library.
"""
import base64
import json
import os
import re
import shutil
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import live  # noqa: E402  (tools/live.py: the pipe client and the part runner)

PIPE = os.environ.get("VICEHOOK_PIPE", live.PIPE)
VERSION = "1"

TOOLS = [
    {"name": "console",
     "description": "Run one line in ViceHook's console in the running game and get back the lines it printed. "
                    "Examples: 'GET_ENTITY_COORDS me false', 'find WEATHER', 'info SET_CLOCK_TIME', 'perf', 'flow'. "
                    "'help' lists every command.",
     "inputSchema": {"type": "object", "properties": {"line": {"type": "string"}}, "required": ["line"]}},
    {"name": "native",
     "description": "Call one game native by name, with arguments as ViceHook's console takes them: numbers, "
                    "true/false, \"text\" (hashed), me, veh, here, x y z, $1 (an earlier result).",
     "inputSchema": {"type": "object", "properties": {
         "name": {"type": "string", "description": "e.g. GET_ENTITY_COORDS or ENTITY::GET_ENTITY_COORDS"},
         "args": {"type": "string", "description": "e.g. 'me false'", "default": ""}}, "required": ["name"]}},
    {"name": "lua",
     "description": "Run Lua code in the game's Lua host, in a fresh sandbox with the vh API a mod gets, or with mod "
                    "in that running mod's own Lua state (its globals and state). Returns what it printed and "
                    "returned. Needs ViceLua.asi, or ViceMenu.asi with Lua mods on.",
     "inputSchema": {"type": "object", "properties": {
         "code": {"type": "string"},
         "mod": {"type": "string", "description": "a running Lua mod's folder name (letters, digits, _ - .)"}},
         "required": ["code"]}},
    {"name": "log",
     "description": "The last lines of ViceHook.log (game build, natives, plugins, faults, self-test lines).",
     "inputSchema": {"type": "object", "properties": {
         "lines": {"type": "integer", "minimum": 1, "maximum": 500, "default": 40},
         "contains": {"type": "string", "description": "only lines with this text", "default": ""}}}},
    {"name": "menu",
     "description": "The menu tree: each plugin menu page (menuPageAdd) as one JSON line with its items, then "
                    "ViceMenu's own pages and the one shown now, when ViceMenu answers.",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "picture",
     "description": "A picture of the running game as a PNG: 'overlay' is what ViceHook and plugins draw "
                    "(transparent elsewhere), 'frame' the frame the game presents (needs [overlay] in_frame), "
                    "'window' the game's window (PrintWindow; never a screen capture).",
     "inputSchema": {"type": "object", "properties": {
         "kind": {"type": "string", "enum": ["overlay", "frame", "window"], "default": "overlay"}}}},
    {"name": "reload",
     "description": "Copy .asi files (full paths) into the game's mods folder, then reload every plugin. Plugins "
                    "load from copies, so a file can be replaced while the game runs. A changed ViceHook.dll still "
                    "needs a restart of the game.",
     "inputSchema": {"type": "object", "properties": {
         "asi": {"type": "array", "items": {"type": "string"}, "default": []}}}},
    {"name": "run_part",
     "description": "Run one part of a test plugin's in-game self-test through a reload, answering its picture, "
                    "key and pipe asks, and return its PASS and FAIL lines. Parts of ViceHookTest.asi: pipe, draw, "
                    "marker, hud, helpers, phone, lock, frame, default. The plugin must be in the mods folder with "
                    "its word file (ViceHookTest.selftest) saying hold.",
     "inputSchema": {"type": "object", "properties": {
         "part": {"type": "string"},
         "plugin": {"type": "string", "enum": ["ViceHookTest", "ViceMenu"], "default": "ViceHookTest"},
         "asi": {"type": "array", "items": {"type": "string"}, "default": []},
         "minutes": {"type": "number", "default": 5}}, "required": ["part"]}},
    {"name": "fixture",
     "description": "Set the game up in a named ready state and check it took: onfoot (out of any seat, scenario or "
                    "vehicle; at place when given), penthouse and keys (on foot there), car (in a spawned car's "
                    "driver seat), pausemap (the pause map open; B twice closes it), checking (the save has a "
                    "checking account, read with the money line). place is a name (penthouse, "
                    "keys) or x,y,z. An error says what didn't take.",
     "inputSchema": {"type": "object", "properties": {
         "name": {"type": "string", "enum": ["onfoot", "penthouse", "keys", "car", "pausemap", "checking"]},
         "place": {"type": "string"}}, "required": ["name"]}},
]


class ToolError(Exception):
    pass


def ask(line, timeout=60):
    """One console line through the pipe: its printed lines, or ToolError when the pipe or the line failed."""
    reply = live.pipe_send(line, timeout=timeout, name=PIPE)
    if reply.startswith("pipe:"):
        raise ToolError("no answer from the game's control pipe (%s). Is the game running with ViceHook.ini "
                        "[pipe] on = 1?" % reply[5:].strip())
    try:
        j = json.loads(reply)
    except ValueError:
        raise ToolError("the pipe answered something that isn't JSON: " + reply[:200])
    if not j.get("ok"):
        raise ToolError("\n".join(j.get("lines") or ["failed"]))
    return j.get("lines") or []


def mods_folder():
    for line in ask("where"):
        if line.startswith("mods folder: "):
            return line[len("mods folder: "):]
    raise ToolError("ViceHook didn't say where its mods folder is (a ViceHook older than its 'where' command?)")


def text(s):
    return {"content": [{"type": "text", "text": s}]}


def call(name, a):
    if name == "console":
        return text("\n".join(ask(a["line"])))
    if name == "native":
        return text("\n".join(ask((a["name"].split("::")[-1] + " " + a.get("args", "")).strip())))
    if name == "lua":
        if len(a["code"].encode("utf-8")) > 30000:
            raise ToolError("the code is too long: the event bus takes 32 KiB with its wrapping")
        code = base64.b64encode(a["code"].encode("utf-8")).decode("ascii")  # one pipe line, any code
        mod = a.get("mod") or ""
        if mod and not re.fullmatch(r"[A-Za-z0-9_.-]{1,64}", mod):
            raise ToolError("mod is a Lua mod's folder name: letters, digits, _ - and ., up to 64")
        return text("\n".join(ask("lua " + ("@" + mod + " " if mod else "") + "b64:" + code, timeout=30)))
    if name == "menu":
        return text("\n".join(ask("menu", timeout=15)))
    if name == "log":
        n = int(a.get("lines", 40))
        line = "log %d %s" % (n, a.get("contains", ""))
        return text("\n".join(ask(line.strip())))
    if name == "picture":
        kind = a.get("kind", "overlay")
        if kind == "window":
            path = os.path.join(tempfile.gettempdir(), "vicehook-window.png")
            if not live.window_picture(live.game_pid(), path):
                raise ToolError("no game window found (larp.exe or victory.exe)")
        else:
            mods = mods_folder()
            path = os.path.join(mods, "ViceFrame.png" if kind == "frame" else "ViceOverlay.png")
            if os.path.exists(path):
                os.remove(path)
            ask("frameshot" if kind == "frame" else "overlayshot")
            for _ in range(50):
                if os.path.exists(path):
                    break
                time.sleep(0.1)
            time.sleep(0.3)  # written in full
            if not os.path.exists(path):
                raise ToolError("ViceHook didn't write %s within 5 s" % os.path.basename(path))
        with open(path, "rb") as f:
            data = base64.b64encode(f.read()).decode("ascii")
        return {"content": [{"type": "image", "data": data, "mimeType": "image/png"},
                            {"type": "text", "text": "%s picture, saved at %s" % (kind, path)}]}
    if name == "reload":
        files = a.get("asi") or []
        if files:
            mods = mods_folder()
            for f in files:
                if not f.lower().endswith(".asi") or not os.path.isfile(f):
                    raise ToolError("not an .asi file: " + f)
                shutil.copy2(f, mods)
        lines = ask("reload")
        return text("\n".join(["copied: " + ", ".join(os.path.basename(f) for f in files)] if files else []) +
                    ("\n" if files else "") + "\n".join(lines))
    if name == "run_part":
        mods = mods_folder()
        out = os.path.join(tempfile.gettempdir(), "vicehook-live", time.strftime("%Y%m%d-%H%M%S-") +
                           "".join(c if c.isalnum() or c in "-_" else "_" for c in a["part"]))
        res = live.run_part(mods, a["part"], a.get("plugin", "ViceHookTest"), a.get("asi") or [], out=out,
                            minutes=float(a.get("minutes", 5)), pid=live.game_pid(), pipe=PIPE)
        keep = [l for l in res["lines"] if live.CHECK.search(l) or "selftest: done" in l]
        out = text("\n".join(keep + [live.summary(res, a["part"])]))
        if res["verdict"] != "PASS":
            out["isError"] = True
        return out
    if name == "fixture":
        ok, how = live.fixture(a["name"], a.get("place"), PIPE, live.game_pid(), tempfile.gettempdir())
        out = text(how)
        if not ok:
            out["isError"] = True
        return out
    raise ToolError("no tool " + name)


def handle(msg):
    """One JSON-RPC message in, its answer (or None for a notification)."""
    mid, method, params = msg.get("id"), msg.get("method"), msg.get("params") or {}
    if mid is None:
        return None  # notifications (initialized, cancelled): nothing to answer
    if method == "initialize":
        result = {"protocolVersion": params.get("protocolVersion", "2025-06-18"),
                  "capabilities": {"tools": {}},
                  "serverInfo": {"name": "vicehook", "version": VERSION},
                  "instructions": "Tools for a running GTA VI game with ViceHook: run natives, Lua and console lines, "
                                  "read ViceHook.log, take pictures, reload plugins and run self-test parts. "
                                  "Story mode only."}
    elif method == "ping":
        result = {}
    elif method == "tools/list":
        result = {"tools": TOOLS}
    elif method == "tools/call":
        try:
            result = call(params.get("name"), params.get("arguments") or {})
        except (ToolError, KeyError, OSError) as e:
            msg_ = "missing argument %s" % e if isinstance(e, KeyError) else str(e)
            result = {"content": [{"type": "text", "text": msg_}], "isError": True}
    else:
        return {"jsonrpc": "2.0", "id": mid, "error": {"code": -32601, "message": "no method " + str(method)}}
    return {"jsonrpc": "2.0", "id": mid, "result": result}


def serve(inp=sys.stdin, out=sys.stdout):
    for line in inp:
        line = line.strip()
        if not line:
            continue
        try:
            msg = json.loads(line)
        except ValueError:
            reply = {"jsonrpc": "2.0", "id": None, "error": {"code": -32700, "message": "not JSON"}}
        else:
            reply = handle(msg)
        if reply is not None:
            out.write(json.dumps(reply) + "\n")
            out.flush()


# ---- selftest: the server as a client starts it, against live.py's stand-in for the game
def selftest():
    if os.name != "nt":
        print("mcp selftest: skipped (Windows named pipes)")
        return 0
    import subprocess
    fails = []

    def expect(what, ok, detail=""):
        print("%s: %s%s" % ("PASS" if ok else "FAIL", what, " (%s)" % detail if detail else ""))
        if not ok:
            fails.append(what)

    with tempfile.TemporaryDirectory() as tmp:
        mods = os.path.join(tmp, "mods")
        os.makedirs(os.path.join(mods, "shots"))
        name = "ViceHookMcpTest%d" % os.getpid()

        def j(ok, lines):  # as ViceHook writes it: no spaces
            return json.dumps({"ok": ok, "lines": lines}, separators=(",", ":"))

        class Game(live.FakeGame):
            def answer(self, line):
                self.got.append(line)
                if line == "where":
                    return j(True, ["mods folder: " + mods, "log: " + self.log])
                if line.startswith("log "):
                    return j(True, ["[00:00:01.000] ViceHook started"])
                if line.startswith("lua @nomod "):
                    return j(False, ["no Lua mod nomod is running"])
                if line.startswith("lua "):
                    return j(True, ["3"])
                if line == "menu":
                    return j(True, ['{"page":1,"title":"Test","items":[]}', '{"id":2,"pages":[],"open":"Main"}'])
                if line.startswith("NOPE"):
                    return j(False, ["no native NOPE"])
                if line == "GET_ENTITY_COORDS me false":
                    return j(True, ["$1 = (-5.43, -938.07, 193.52)"])
                if line == "HAS_COLLISION_LOADED_AROUND_ENTITY me":
                    return j(True, ["$2 = true"])
                if line == "reload":
                    threading.Thread(target=self.play, daemon=True).start()
                elif line == "overlayshot":
                    live.write_png(os.path.join(mods, "ViceOverlay.png"), 2, 2, b"\x00\xff\x00\xff" * 4)
                return j(True, [line])

        game = Game(mods, name, ["selftest PASS [strict]: one", "selftest: done (part): 1 PASS, 0 FAIL"])
        env = dict(os.environ, VICEHOOK_PIPE=name)
        p = subprocess.Popen([sys.executable, os.path.abspath(__file__)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                             env=env, text=True, bufsize=1)
        n = [0]

        def rpc(method, params=None, notify=False):
            msg = {"jsonrpc": "2.0", "method": method}
            if params is not None:
                msg["params"] = params
            if not notify:
                n[0] += 1
                msg["id"] = n[0]
            p.stdin.write(json.dumps(msg) + "\n")
            p.stdin.flush()
            return None if notify else json.loads(p.stdout.readline())

        r = rpc("initialize", {"protocolVersion": "2025-06-18", "capabilities": {},
                               "clientInfo": {"name": "selftest", "version": "0"}})
        expect("initialize names the server and offers tools",
               r["result"]["serverInfo"]["name"] == "vicehook" and "tools" in r["result"]["capabilities"])
        rpc("notifications/initialized", notify=True)
        names = [t["name"] for t in rpc("tools/list")["result"]["tools"]]
        expect("tools/list has the nine tools",
               names == ["console", "native", "lua", "log", "menu", "picture", "reload", "run_part", "fixture"], repr(names))

        def tool(name_, args):
            return rpc("tools/call", {"name": name_, "arguments": args})["result"]

        r = tool("native", {"name": "ENTITY::GET_ENTITY_COORDS", "args": "me false"})
        expect("native sends NAME ARGS and returns the answer", "-938.07" in r["content"][0]["text"] and not r.get("isError"))
        r = tool("console", {"line": "NOPE"})
        expect("a line the console refuses is an error with its text",
               r.get("isError") and "no native NOPE" in r["content"][0]["text"])
        r = tool("lua", {"code": "return 1 + 2\n"})
        expect("lua sends the code as one line and returns what came back", r["content"][0]["text"] == "3" and
               base64.b64decode(game.got[-1][len("lua b64:"):]) == b"return 1 + 2\n", game.got[-1])
        r = tool("lua", {"code": "return x", "mod": "clock-hud"})
        expect("lua with mod sends @MOD before the base64", game.got[-1].startswith("lua @clock-hud b64:") and
               base64.b64decode(game.got[-1][len("lua @clock-hud b64:"):]) == b"return x", game.got[-1])
        r = tool("lua", {"code": "return x", "mod": "nomod"})
        expect("lua in a mod that isn't running is an error with the host's words",
               r.get("isError") and "no Lua mod nomod is running" in r["content"][0]["text"])
        r = tool("lua", {"code": "x", "mod": "a b"})
        expect("a mod name with a space is refused before it reaches the game", r.get("isError") and not
               game.got[-1].startswith("lua @a"), game.got[-1])
        r = tool("menu", {})
        expect("menu returns the pages as JSON lines", game.got[-1] == "menu" and
               r["content"][0]["text"].splitlines()[0].startswith('{"page":1'))
        r = tool("log", {"lines": 5, "contains": "started"})
        expect("log asks for N lines with the text", game.got[-1] == "log 5 started" and "started" in r["content"][0]["text"])
        r = tool("picture", {"kind": "overlay"})
        png = base64.b64decode(r["content"][0]["data"])
        expect("picture returns the overlay as a PNG", r["content"][0]["type"] == "image" and png[:4] == b"\x89PNG")
        asi = os.path.join(tmp, "New.asi")
        with open(asi, "wb") as f:
            f.write(b"x")
        game.script = []
        r = tool("reload", {"asi": [asi]})
        expect("reload copies the .asi into the mods folder and reloads",
               os.path.exists(os.path.join(mods, "New.asi")) and game.got[-1] == "reload", game.got[-1])
        time.sleep(0.3)
        game.script = ["selftest PASS [strict]: one", "selftest: done (part): 1 PASS, 0 FAIL"]
        r = tool("run_part", {"part": "pipe", "minutes": 0.5})
        expect("run_part runs a part and returns its lines", "live: PASS part pipe" in r["content"][0]["text"] and
               not r.get("isError"), r["content"][0]["text"][:300])
        r = rpc("tools/call", {"name": "console", "arguments": {}})["result"]
        expect("a missing argument is an error, not a crash", r.get("isError") and "line" in r["content"][0]["text"])
        r = tool("fixture", {"name": "onfoot", "place": "penthouse"})
        expect("fixture onfoot at the penthouse lets go, moves there and checks it", not r.get("isError") and
               "SET_ENTITY_COORDS me -5.90 -937.30 195.50 false false false false -1.0" in game.got and
               "at -5.4 -938.1 193.5" in r["content"][0]["text"], r["content"][0]["text"])
        r = tool("fixture", {"name": "sofa"})
        expect("a fixture that doesn't exist is an error that lists them", r.get("isError") and "onfoot" in r["content"][0]["text"])
        expect("an unknown method is a JSON-RPC error", "error" in rpc("resources/list"))
        p.stdin.close()
        p.wait(10)
        game.stop = True
        live.pipe_send("", timeout=1, name=name)
    print("mcp selftest: %s" % ("PASS" if not fails else "FAIL: " + ", ".join(fails)))
    return 1 if fails else 0


if __name__ == "__main__":
    if sys.argv[1:] == ["selftest"]:
        sys.exit(selftest())
    serve()
