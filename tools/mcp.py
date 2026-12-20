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
    fixture      set the game up in a named ready state (on foot somewhere, in a car, the pause map open) and check it
    player       where the player is, and a teleport (on foot, once the world there has loaded)
    world        the clock and the weather, read and set
    stats        frame time, the entity pools' counts, the game's memory and each plugin's time per frame
    log_stream   ViceHook.log's new lines since the last call, optionally only those with a text, waiting for some
    pad          a sequence of pad presses with waits between them
    wait_until   wait for a log line or a native's answer, up to a timeout, instead of a fixed sleep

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
    {"name": "player",
     "description": "Where the player is (x y z, heading, in a vehicle or not). With teleport (a place name: "
                    "penthouse, keys; or x,y,z) the player is first let go of any seat or vehicle and stood there "
                    "once the world has loaded, as the onfoot fixture does.",
     "inputSchema": {"type": "object", "properties": {"teleport": {"type": "string"}}}},
    {"name": "world",
     "description": "The game's clock and weather. time ('HH:MM') sets the clock, weather a weather type by name "
                    "(SUNNY, CLOUDS, AM_Fog... as the game's weather.xml names them). Either way the clock and the "
                    "weather now come back.",
     "inputSchema": {"type": "object", "properties": {"time": {"type": "string"}, "weather": {"type": "string"}}}},
    {"name": "stats",
     "description": "How the game is running: the last frame's time and the frame rate, how full the ped, vehicle "
                    "and object pools are, the game process's memory (working set and private bytes) and each "
                    "plugin's time per frame.",
     "inputSchema": {"type": "object", "properties": {}}},
    {"name": "log_stream",
     "description": "The lines added to ViceHook.log since 'since' (the 'next' an earlier call gave; leave it out for "
                    "where the log ends now), only those holding 'contains' when given. With wait, waits up to that "
                    "many seconds (60 at most) for a first new line. Ends with 'next: N' for the next call.",
     "inputSchema": {"type": "object", "properties": {
         "since": {"type": "integer", "minimum": 0}, "contains": {"type": "string", "default": ""},
         "wait": {"type": "number", "minimum": 0, "maximum": 60, "default": 0}}}},
    {"name": "pad",
     "description": "Pad presses in order, through ViceHook's pad on slot 0 (no Windows input): steps separated by "
                    "commas, each a button (A B X Y START BACK LB RB UP DOWN LEFT RIGHT) with an optional hold in ms, "
                    "or 'wait SECONDS'. Example: 'BACK, wait 2, LEFT, RIGHT 300'.",
     "inputSchema": {"type": "object", "properties": {"steps": {"type": "string"}}, "required": ["steps"]}},
    {"name": "wait_until",
     "description": "Wait until something is true, up to timeout seconds (30; 600 at most), checking 4 times a "
                    "second: log (a new ViceHook.log line holding this text) or native (a native call, as the "
                    "native tool takes it with its arguments, e.g. 'IS_PED_IN_ANY_VEHICLE me false false false') "
                    "whose answer holds equals. Returns what matched and how long it took, or an error with the "
                    "last answer when time ran out.",
     "inputSchema": {"type": "object", "properties": {
         "log": {"type": "string"}, "native": {"type": "string"}, "equals": {"type": "string"},
         "timeout": {"type": "number", "minimum": 0, "maximum": 600, "default": 30}}}},
]

PAD_BUTTONS = {"A", "B", "X", "Y", "START", "BACK", "LB", "RB", "UP", "DOWN", "LEFT", "RIGHT"}


def weather_types():
    """{name in capitals: the type the game sets}, from menu/weatherlist.h beside this script's tools folder."""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "menu", "weatherlist.h")
    try:
        with open(path, encoding="utf-8") as f:
            return {a.upper(): b for a, b in re.findall(r'\{"([^"]+)", "([^"]+)"\}', f.read())}
    except OSError:
        return {}


def joaat(s):
    h = 0
    for c in s.lower().encode():
        h = (h + c) & 0xFFFFFFFF
        h = (h + (h << 10)) & 0xFFFFFFFF
        h ^= h >> 6
    h = (h + (h << 3)) & 0xFFFFFFFF
    h ^= h >> 11
    return (h + (h << 15)) & 0xFFFFFFFF


def value(lines):
    """The value of a native's answer ("$3 = 12" is 12), or the lines as they are."""
    m = re.match(r"\$\d+ = (.*)$", lines[0]) if lines else None
    return m.group(1) if m else "\n".join(lines)


def log_path():
    for line in ask("where"):
        if line.startswith("log: "):
            return line[len("log: "):]
    raise ToolError("ViceHook didn't say where its log is")


def log_since(path, since):
    """The log's lines from byte SINCE on (all of a log that was started again), and where it ends now."""
    size = os.path.getsize(path)
    if since > size:
        since = 0
    with open(path, "rb") as f:
        f.seek(since)
        data = f.read()
    end = since + data.rfind(b"\n") + 1  # a line being written is left for the next call
    return data[:end - since].decode("utf-8", "replace").splitlines(), end


def game_memory(pid):
    """(working set, private bytes) of the game process in MB, or None."""
    import ctypes
    from ctypes import wintypes

    class Counters(ctypes.Structure):
        _fields_ = [("cb", wintypes.DWORD), ("PageFaultCount", wintypes.DWORD)] + [
            (n, ctypes.c_size_t) for n in ("PeakWorkingSetSize", "WorkingSetSize", "QuotaPeakPagedPoolUsage",
                                           "QuotaPagedPoolUsage", "QuotaPeakNonPagedPoolUsage",
                                           "QuotaNonPagedPoolUsage", "PagefileUsage", "PeakPagefileUsage",
                                           "PrivateUsage")]
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    k32.OpenProcess.restype = wintypes.HANDLE
    h = k32.OpenProcess(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not h:
        return None
    try:
        c = Counters()
        c.cb = ctypes.sizeof(c)
        ok = ctypes.WinDLL("psapi").GetProcessMemoryInfo(wintypes.HANDLE(h), ctypes.byref(c), c.cb)
        return (c.WorkingSetSize / 2**20, c.PrivateUsage / 2**20) if ok else None
    finally:
        k32.CloseHandle(wintypes.HANDLE(h))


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
                            minutes=float(a.get("minutes", 5)), pid=live.game_pid(), pipe=PIPE,
                            say=lambda s: None)  # stdout is this server's JSON-RPC: the view goes in the answer instead
        keep = [l for l in res["lines"] if live.CHECK.search(l) or "selftest: done" in l]
        out = text("\n".join(([res["view"]] if res.get("view") else []) + keep + [live.summary(res, a["part"])]))
        if res["verdict"] != "PASS":
            out["isError"] = True
        return out
    if name == "fixture":
        ok, how = live.fixture(a["name"], a.get("place"), PIPE, live.game_pid(), tempfile.gettempdir())
        out = text(how)
        if not ok:
            out["isError"] = True
        return out
    if name == "player":
        if a.get("teleport"):
            ok, how = live.fixture("onfoot", a["teleport"], PIPE, live.game_pid(), tempfile.gettempdir())
            if not ok:
                raise ToolError("the teleport didn't take: " + how)
        at = value(ask("GET_ENTITY_COORDS me false"))
        heading = value(ask("GET_ENTITY_HEADING me"))
        car = value(ask("IS_PED_IN_ANY_VEHICLE me false false false"))
        return text("at %s, heading %s, %s" % (at, heading, "in a vehicle" if car == "true" else "on foot"))
    if name == "world":
        if a.get("time"):
            m = re.fullmatch(r"(\d{1,2}):(\d\d)", a["time"].strip())
            if not m or int(m.group(1)) > 23 or int(m.group(2)) > 59:
                raise ToolError("time is HH:MM, e.g. 21:30")
            ask("SET_CLOCK_TIME %d %d 0 false" % (int(m.group(1)), int(m.group(2))))
        types = weather_types()
        if a.get("weather"):
            w = types.get(a["weather"].upper(), a["weather"] if a["weather"] in types.values() else None)
            if not w:
                raise ToolError("no weather type %r; some: %s" % (a["weather"], ", ".join(sorted(types)[:12])))
            ask('SET_WEATHER_TYPE "%s" true true true 0.0 true false' % w)
        h, mi = value(ask("GET_CLOCK_HOURS")), value(ask("GET_CLOCK_MINUTES"))
        now = value(ask("GET_PREV_WEATHER_TYPE_HASH_NAME"))
        names = {joaat(b): b for b in types.values()}
        try:
            wname = names.get(int(now, 0) & 0xFFFFFFFF, now)
        except ValueError:
            wname = now
        return text("clock %s:%s, weather %s" % (h, mi.zfill(2), wname))
    if name == "stats":
        frame = value(ask("GET_FRAME_TIME"))
        try:
            frame = "%.1f ms (%.0f fps)" % (float(frame) * 1000, 1 / float(frame)) if float(frame) > 0 else frame
        except ValueError:
            pass
        out = ["frame: " + frame, "pools: " + "; ".join(ask("pools"))]
        mem = game_memory(live.game_pid())
        out.append("game memory: %.0f MB working set, %.0f MB private" % mem if mem else "game memory: no game process")
        out += ["plugins: " + l for l in ask("perf")]
        return text("\n".join(out))
    if name == "log_stream":
        path = log_path()
        since = a.get("since")
        if since is None:
            return text("next: %d" % os.path.getsize(path))
        lines, end = log_since(path, int(since))
        t0 = time.time()
        while not lines and time.time() - t0 < min(float(a.get("wait", 0)), 60):
            time.sleep(0.25)
            lines, end = log_since(path, int(since))
        lines = [l for l in lines if a.get("contains", "") in l]
        return text("\n".join(lines + ["next: %d" % end]))
    if name == "pad":
        steps = [s.strip() for s in a["steps"].split(",") if s.strip()]
        for st in steps:  # all checked before any is pressed
            w = st.split()
            if not ((w[0].lower() == "wait" and len(w) == 2 and re.fullmatch(r"\d+(\.\d+)?", w[1])) or
                    (w[0].upper() in PAD_BUTTONS and (len(w) == 1 or (len(w) == 2 and w[1].isdigit())))):
                raise ToolError("not a step: %r (a button with an optional ms, or 'wait SECONDS')" % st)
        for st in steps:
            w = st.split()
            if w[0].lower() == "wait":
                time.sleep(min(float(w[1]), 60))
            else:
                ask("pad %s %s" % (w[0].upper(), w[1] if len(w) > 1 else "150"))
        return text("pressed: " + ", ".join(steps))
    if name == "wait_until":
        timeout = min(float(a.get("timeout", 30)), 600)
        if bool(a.get("log")) == bool(a.get("native")):
            raise ToolError("give one of log or native")
        if a.get("native") and "equals" not in a:
            raise ToolError("native needs equals: the text its answer should hold")
        t0, last = time.time(), ""
        if a.get("log"):
            path = log_path()
            since = os.path.getsize(path)
        while True:
            if a.get("log"):
                lines, since = log_since(path, since)
                hit = [l for l in lines if a["log"] in l]
                if hit:
                    return text("after %.1f s: %s" % (time.time() - t0, hit[0]))
            else:
                last = value(ask(a["native"]))
                if a["equals"] in last:
                    return text("after %.1f s: %s" % (time.time() - t0, last))
            if time.time() - t0 >= timeout:
                raise ToolError("not within %g s%s" % (timeout, "; the last answer: " + last if last else ""))
            time.sleep(0.25)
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
                    return j(True, ["$1 = (%.2f, %.2f, %.2f)" % self.at])
                if line.startswith("SET_ENTITY_COORDS me "):
                    self.at = tuple(float(v) for v in line.split()[2:5])
                if line == "HAS_COLLISION_LOADED_AROUND_ENTITY me":
                    return j(True, ["$2 = true"])
                if line == "GET_ENTITY_HEADING me":
                    return j(True, ["$3 = 90.00"])
                if line == "IS_PED_IN_ANY_VEHICLE me false false false":
                    return j(True, ["$4 = %s" % ("true" if self.n_car > 0 else "false")])
                if line.startswith("SET_CLOCK_TIME "):
                    self.clock = tuple(int(v) for v in line.split()[1:3])
                if line in ("GET_CLOCK_HOURS", "GET_CLOCK_MINUTES"):
                    return j(True, ["$5 = %d" % self.clock[line.endswith("MINUTES")]])
                if line.startswith("SET_WEATHER_TYPE "):
                    self.weather = joaat(line.split('"')[1])
                if line == "GET_PREV_WEATHER_TYPE_HASH_NAME":
                    return j(True, ["$6 = %d" % self.weather])
                if line == "GET_FRAME_TIME":
                    return j(True, ["$7 = 0.0200"])
                if line == "pools":
                    return j(True, ["peds 130/600, vehicles 306/700, objects 900/4000"])
                if line == "perf":
                    return j(True, ["ViceHookTest.asi 0.10 ms"])
                if line.startswith("IS_PED_IN_ANY_VEHICLE"):
                    self.n_car -= 1
                if line == "reload":
                    threading.Thread(target=self.play, daemon=True).start()
                elif line == "overlayshot":
                    live.write_png(os.path.join(mods, "ViceOverlay.png"), 2, 2, b"\x00\xff\x00\xff" * 4)
                return j(True, [line])

        game = Game(mods, name, ["selftest PASS [strict]: one", "selftest: done (part): 1 PASS, 0 FAIL"])
        game.clock, game.weather, game.n_car, game.at = (12, 0), 0, 0, (-5.43, -938.07, 193.52)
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
        expect("tools/list has the fifteen tools",
               names == ["console", "native", "lua", "log", "menu", "picture", "reload", "run_part", "fixture", "player",
                         "world", "stats", "log_stream", "pad", "wait_until"], repr(names))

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
               "at -5.9 -937.3 195.5" in r["content"][0]["text"], r["content"][0]["text"])
        r = tool("fixture", {"name": "sofa"})
        expect("a fixture that doesn't exist is an error that lists them", r.get("isError") and "onfoot" in r["content"][0]["text"])
        game.at = (-5.43, -938.07, 193.52)
        r = tool("player", {})
        expect("player says where the player is, the heading and on foot",
               r["content"][0]["text"] == "at (-5.43, -938.07, 193.52), heading 90.00, on foot", r["content"][0]["text"])
        r = tool("player", {"teleport": "keys"})
        expect("player teleport goes through the onfoot fixture", not r.get("isError") and
               any(l.startswith("SET_ENTITY_COORDS me -2328.35") for l in game.got), r["content"][0]["text"])
        r = tool("world", {"time": "21:05", "weather": "sunny"})
        expect("world sets the clock and the weather by name and reads them back",
               r["content"][0]["text"] == "clock 21:05, weather AM_Sunny" and
               'SET_WEATHER_TYPE "AM_Sunny" true true true 0.0 true false' in game.got, r["content"][0]["text"])
        r = tool("world", {"weather": "hail2"})
        expect("world refuses a weather type the game doesn't have", r.get("isError") and "hail2" in r["content"][0]["text"])
        r = tool("stats", {})
        t = r["content"][0]["text"]
        expect("stats: frame time, pools and plugins", "frame: 20.0 ms (50 fps)" in t and "vehicles 306/700" in t and
               "plugins: ViceHookTest.asi" in t, t)
        r = tool("log_stream", {})
        start = int(r["content"][0]["text"].split()[-1])
        game.write("one new line")
        game.write("selftest: two new lines")
        r = tool("log_stream", {"since": start, "contains": "selftest"})
        t = r["content"][0]["text"].splitlines()
        expect("log_stream gives the new lines with the text, and where to go on from", len(t) == 2 and
               t[0].endswith("selftest: two new lines") and int(t[1].split()[1]) > start, repr(t))
        r = tool("log_stream", {"since": int(t[1].split()[1]), "wait": 0.5})
        expect("log_stream with nothing new waits and says so", r["content"][0]["text"].startswith("next: "))
        r = tool("pad", {"steps": "BACK, wait 0.1, LEFT 300"})
        expect("pad presses the steps in order", game.got[-2:] == ["pad BACK 150", "pad LEFT 300"], repr(game.got[-2:]))
        r = tool("pad", {"steps": "BACK, JUMP"})
        expect("pad checks every step before pressing any", r.get("isError") and game.got[-1] == "pad LEFT 300")
        threading.Timer(0.6, lambda: game.write("selftest: the car arrived")).start()
        r = tool("wait_until", {"log": "car arrived", "timeout": 5})
        expect("wait_until a log line returns when it comes", not r.get("isError") and
               "car arrived" in r["content"][0]["text"], r["content"][0]["text"])
        game.n_car = 0
        r = tool("wait_until", {"native": "IS_PED_IN_ANY_VEHICLE me false false false", "equals": "true", "timeout": 0.6})
        expect("wait_until a native gives up after the timeout with its last answer", r.get("isError") and
               "the last answer: false" in r["content"][0]["text"], r["content"][0]["text"])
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
