"""Builds the API reference for the site: one page for each export of ViceHook.dll and each Lua `vh` function,
an index of all of them, and the Lua cookbook as a page.

The exports come from sdk/abi/exports.txt (name and first release) and sdk/inc/main.h (the declaration and the
comment above it). The Lua functions come from tools/vh.d.lua (the signature) and docs/lua-api.md (what each one
does). Natives keep their own page, natives.html, where natives.html#NAME links to one native.

    python tools/apidocs.py [OUT]      write OUT/api.html and OUT/api/ (default build/site); for the site, OUT is
                                       its vicehook folder
    python tools/apidocs.py check      build into a temp folder and fail when an export or a vh function has no
                                       page or no description
    python tools/apidocs.py selftest   the parser's own checks
"""
import html
import pathlib
import re
import shutil
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
SITE = "https://projects.ethanaldrich.net"
HOME = SITE + "/vicehook/"
BASE = HOME + "api/"
REPO = "https://github.com/0x000NULL/vicehook"

STYLE = """
:root { color-scheme: light dark; --fg: #1b1b1b; --bg: #fff; --dim: #666; --line: #ddd; --hi: #f3f3f3; }
@media (prefers-color-scheme: dark) { :root { --fg: #e6e6e6; --bg: #141414; --dim: #9a9a9a; --line: #333; --hi: #1f1f1f; } }
body { margin: 0 auto; max-width: 60rem; padding: 1rem; font: 15px/1.5 system-ui, sans-serif; color: var(--fg); background: var(--bg); }
h1 { font-size: 1.4rem; margin: .2rem 0; word-break: break-word; }
h2 { font-size: 1.1rem; margin: 1.4rem 0 .4rem; }
h3 { font-size: 1rem; margin: 1.2rem 0 .3rem; }
a { color: inherit; }
.dim, nav { color: var(--dim); }
pre { background: var(--hi); padding: .6rem .8rem; overflow-x: auto; border-radius: 4px; font: 13px/1.4 ui-monospace, Consolas, monospace; }
code { font: 13px ui-monospace, Consolas, monospace; }
table { border-collapse: collapse; width: 100%; }
th, td { text-align: left; padding: .25rem .5rem; border-bottom: 1px solid var(--line); vertical-align: top; }
ul.cols { columns: 16rem; padding-left: 1.2rem; }
"""

PAGE = """<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{title}</title>
<meta name="description" content="{desc}">
<link rel="canonical" href="{url}">
<link rel="icon" href="/favicon.svg" type="image/svg+xml">
<style>{style}</style>
</head>
<body>
<nav><a href="{up}">ViceHook</a> / <a href="{up}api.html">API reference</a>{crumb}</nav>
{body}
<p class="dim">Made from ViceHook's <a href="{repo}">source</a> by tools/apidocs.py.</p>
</body>
</html>
"""


# ---- Markdown, just what the docs use --------------------------------------------------------------------------

def inline(text):
    """Inline markdown (code, links, bold, italics) to HTML. Code spans are cut out first so nothing inside them
    is read as markup."""
    parts = re.split(r"(`[^`]+`)", text)
    out = []
    for part in parts:
        if len(part) > 1 and part.startswith("`") and part.endswith("`"):
            out.append("<code>" + html.escape(part[1:-1]) + "</code>")
            continue
        s = html.escape(part, quote=False)
        s = re.sub(r"\[([^\]]+)\]\(([^)\s]+)\)", lambda m: '<a href="%s">%s</a>' % (link(m.group(2)), m.group(1)), s)
        s = re.sub(r"\*\*([^*]+)\*\*", r"<strong>\1</strong>", s)
        s = re.sub(r"(?<![\w*])\*([^*\s][^*]*)\*(?![\w*])", r"<em>\1</em>", s)
        out.append(s)
    return "".join(out)


def link(target):
    """A link in a doc of the repo points into the repo on GitHub; web links stay as they are."""
    if re.match(r"[a-z]+:", target) or target.startswith("#"):
        return html.escape(target)
    path = (pathlib.PurePosixPath("docs") / target).as_posix()
    parts = []
    for p in path.split("/"):
        if p == "..":
            if parts:
                parts.pop()
        elif p != ".":
            parts.append(p)
    return html.escape(REPO + "/blob/main/" + "/".join(parts))


def markdown(text, shift=0):
    """Block markdown to HTML: headings (moved down SHIFT levels), paragraphs, fenced code, lists, tables."""
    out, para, i = [], [], 0
    lines = text.splitlines()

    def flush():
        if para:
            out.append("<p>" + inline(" ".join(para)) + "</p>")
            para.clear()

    while i < len(lines):
        line = lines[i]
        if line.startswith("```"):
            flush()
            lang = line[3:].strip()
            body = []
            i += 1
            while i < len(lines) and not lines[i].startswith("```"):
                body.append(lines[i])
                i += 1
            cls = ' class="language-%s"' % html.escape(lang) if lang else ""
            out.append("<pre><code%s>%s</code></pre>" % (cls, html.escape("\n".join(body))))
            i += 1
            continue
        m = re.match(r"(#{1,6})\s+(.*)", line)
        if m:
            flush()
            level = min(6, len(m.group(1)) + shift)
            out.append("<h%d id=\"%s\">%s</h%d>" % (level, slug(m.group(2)), inline(m.group(2)), level))
            i += 1
            continue
        if line.startswith("|"):
            flush()
            rows = []
            while i < len(lines) and lines[i].startswith("|"):
                rows.append(table_cells(lines[i]))
                i += 1
            out.append(table(rows))
            continue
        if re.match(r"\s*([-*]|\d+\.)\s", line):
            flush()
            ordered = bool(re.match(r"\s*\d+\.", line))
            items = []
            while i < len(lines) and lines[i].strip():
                m = re.match(r"\s*([-*]|\d+\.)\s+(.*)", lines[i])
                if m:
                    items.append(m.group(2))
                elif items:
                    items[-1] += " " + lines[i].strip()
                i += 1
            tag = "ol" if ordered else "ul"
            out.append("<%s>%s</%s>" % (tag, "".join("<li>" + inline(t) + "</li>" for t in items), tag))
            continue
        if not line.strip():
            flush()
        else:
            para.append(line.strip())
        i += 1
    flush()
    return "\n".join(out)


def table_cells(line):
    s = line.strip().strip("|")
    cells, cur, code = [], "", False
    for ch in s:  # a bar inside a code span is not a cell break
        if ch == "`":
            code = not code
        if ch == "|" and not code:
            cells.append(cur.strip())
            cur = ""
        else:
            cur += ch
    cells.append(cur.strip())
    return cells


def table(rows):
    rows = [r for r in rows if not all(re.fullmatch(r":?-+:?", c) for c in r)]
    if not rows:
        return ""
    head = "".join("<th>" + inline(c) + "</th>" for c in rows[0])
    body = "".join("<tr>" + "".join("<td>" + inline(c) + "</td>" for c in r) + "</tr>" for r in rows[1:])
    return "<table><thead><tr>%s</tr></thead><tbody>%s</tbody></table>" % (head, body)


def slug(text):
    s = re.sub(r"[^a-z0-9 _-]", "", text.lower().replace("`", ""))
    return re.sub(r"[\s]+", "-", s.strip())


# ---- The exports: sdk/abi/exports.txt and sdk/inc/main.h --------------------------------------------------------

def read_exports(text):
    """[(name, since, declaration)] from exports.txt."""
    out = []
    for line in text.splitlines():
        if not line.strip() or line.startswith("#"):
            continue
        name, since, decl = re.split(r"\s{2,}", line.strip(), maxsplit=2)
        out.append((name, since, decl))
    return out


DECL = re.compile(r"^VH_API\s+(?:VH_DEPRECATED\([^)]*\)\s+)?[^;(]*?\b(\w+)\s*\(")


def read_header(text):
    """For each export declared in main.h: its line, its section, the comment block above its group, the
    types and constants between that comment and it, and the other exports of the group.

    A group is a comment block and the run of lines after it up to the next comment block or blank line. Every
    VH_API line in the run shares the block."""
    lines = text.splitlines()
    info, section = {}, ""
    comment, extra, group = [], [], []

    def close():
        for name in group:
            info[name]["group"] = list(group)

    for n, line in enumerate(lines, 1):
        s = line.strip()
        m = re.match(r"//\s*----\s*(.*?)\s*-*$", s)
        if m:
            close()
            section, comment, extra, group = m.group(1), [], [], []
            continue
        if s.startswith("//"):
            if group or extra and not comment:
                close()
                comment, extra, group = [], [], []
            elif extra:  # a comment after a typedef still belongs to the same group
                extra.append(line)
                continue
            comment.append(s[2:].strip())
            continue
        if not s:
            close()
            comment, extra, group = [], [], []
            continue
        m = DECL.match(s)
        if m:
            name = m.group(1)
            info[name] = {"line": n, "section": section, "comment": " ".join(c for c in comment if c),
                          "extra": "\n".join(extra), "decl": s}
            group.append(name)
            continue
        if not s.startswith("#pragma") and not s.startswith("#include"):
            extra.append(line)
    close()
    return info


def plugins_rows(text):
    """The one-line summaries in docs/PLUGINS.md's tables, by export name."""
    out = {}
    for line in text.splitlines():
        if not line.startswith("| `"):
            continue
        cells = table_cells(line)
        if len(cells) < 2:
            continue
        for name in re.findall(r"`(\w+)\(", cells[0]):
            out.setdefault(name, cells[1])
    return out


# ---- The Lua functions: tools/vh.d.lua and docs/lua-api.md ------------------------------------------------------

def read_stubs(text):
    """[(name, params, annotations)] for each `function vh....` in vh.d.lua, in file order."""
    out, notes = [], []
    for line in text.splitlines():
        if line.startswith("---@param") or line.startswith("---@return"):
            notes.append(line[3:])
            continue
        m = re.match(r"function (vh(?:\.\w+)+)\((.*)\)\s*end", line)
        if m:
            out.append((m.group(1), m.group(2), list(notes)))
        if not line.startswith("---"):
            notes = []
    return out


def lua_docs(text):
    """What docs/lua-api.md says of each vh function: {name: (heading path, since, text)}. A table row whose first
    cell names the function wins; then a ### heading that names it; then the first section that mentions it."""
    sections, h2, h3, since = [], "", "", ""
    cur = None
    for line in text.splitlines():
        m = re.match(r"#\s+(.*)", line)
        if m and cur is None:  # the text above the first section is a section of its own, under the title
            cur = {"h2": m.group(1), "h3": "", "lines": []}
            sections.append(cur)
            continue
        m = re.match(r"(##+)\s+(.*)", line)
        if m:
            if len(m.group(1)) == 2:
                h2, h3 = m.group(2), ""
                since = ""
            else:
                h3 = m.group(2)
            cur = {"h2": h2, "h3": h3, "lines": []}
            sections.append(cur)
            continue
        if cur is not None:
            cur["lines"].append(line)
            if not since:
                ms = re.match(r"Since (\d+\.\d+\.\d+)", line)
                if ms:
                    since = ms.group(1)
            cur.setdefault("since", since)
            if since and not cur.get("since"):
                cur["since"] = since
    found = {}
    for sec in sections:
        for line in sec["lines"]:
            if line.startswith("| `"):
                cells = table_cells(line)
                for name in re.findall(r"`(vh(?:\.\w+)+)\(", cells[0]):
                    if name not in found and len(cells) > 1:
                        found[name] = (sec, "row", "| " + " | ".join(cells) + " |")
    for sec in sections:
        for name in re.findall(r"`(vh(?:\.\w+)+)\(", sec["h3"]):
            if name not in found:
                found[name] = (sec, "h3", "\n".join(sec["lines"]))
    mentions = {}
    for sec in sections:
        for block in blocks(sec["lines"]):
            for name in re.findall(r"\b(vh(?:\.\w+)+)(?:\(|`)", block):
                mentions.setdefault(name, (sec, "mention", block))
    return found, mentions


def blocks(lines):
    """A section's paragraphs and list items, each as markdown text. A code block goes with the paragraph before it
    when that paragraph ends in a colon, and is left out otherwise; tables are left out."""
    out, cur, code, fence = [], [], None, ""
    for line in lines:
        if line.startswith("```"):
            if code is None:
                if cur:
                    out.append(" ".join(cur))
                    cur = []
                code, fence = [], line
            else:
                if out and out[-1].rstrip().endswith(":"):
                    out[-1] += "\n\n" + fence + "\n" + "\n".join(code) + "\n```"
                code = None
            continue
        if code is not None:
            code.append(line)
            continue
        if line.startswith("|"):
            continue
        if not line.strip() or re.match(r"\s*([-*]|\d+\.)\s", line):
            if cur:
                out.append(" ".join(cur))
            cur = [re.sub(r"^\s*([-*]|\d+\.)\s+", "", line).strip()] if line.strip() else []
            continue
        cur.append(line.strip())
    if cur:
        out.append(" ".join(cur))
    return out


# ---- Pages --------------------------------------------------------------------------------------------------------

def page(title, desc, url, up, crumb, body):
    return PAGE.format(title=html.escape(title), desc=html.escape(desc, quote=True), url=url, style=STYLE, up=up,
                       crumb=crumb, body=body, repo=REPO)


def first_sentence(text, cap=155):
    s = re.sub(r"`", "", re.sub(r"\s+", " ", text)).strip()
    m = re.match(r"(.{20,}?[.!?])(\s|$)", s)
    s = m.group(1) if m else s
    return s if len(s) <= cap else s[:cap - 3].rsplit(" ", 1)[0] + "..."


def lua_file(name):
    return name + ".html"


def build(site):
    """Writes SITE/api.html (the index) and the pages under SITE/api/. SITE is the site's vicehook folder, or any
    folder to build into: only SITE/api.html and SITE/api/ are replaced."""
    out = site / "api"
    exports = read_exports((ROOT / "sdk/abi/exports.txt").read_text(encoding="utf-8"))
    header = read_header((ROOT / "sdk/inc/main.h").read_text(encoding="utf-8"))
    summaries = plugins_rows((ROOT / "docs/PLUGINS.md").read_text(encoding="utf-8"))
    stubs = read_stubs((ROOT / "tools/vh.d.lua").read_text(encoding="utf-8"))
    found, mentions = lua_docs((ROOT / "docs/lua-api.md").read_text(encoding="utf-8"))

    if out.exists():
        shutil.rmtree(out)
    (out / "c").mkdir(parents=True)
    (out / "lua").mkdir(parents=True)
    problems, written = [], []

    # One page per export.
    by_section = {}
    for name, since, decl in exports:
        h = header.get(name)
        if not h:
            problems.append("export %s is in exports.txt but not declared in main.h" % name)
            continue
        by_section.setdefault(h["section"], []).append((name, since))
        version = "the next release" if since == "next" else "ViceHook " + since
        text = h["comment"] or summaries.get(name, "")
        if not text:
            problems.append("export %s has no comment in main.h and no row in docs/PLUGINS.md" % name)
        body = ["<h1><code>%s</code></h1>" % html.escape(name),
                "<p class=\"dim\">%s. Since %s.</p>" % (html.escape(h["section"]), html.escape(version)),
                "<pre><code>%s</code></pre>" % html.escape(decl)]
        if summaries.get(name):
            body.append("<p><strong>In short:</strong> %s</p>" % inline(summaries[name]))
        if h["comment"]:
            body.append("<h2>From main.h</h2><p>%s</p>" % inline_header(h["comment"]))
        if h["extra"].strip():
            body.append("<h2>Types and constants</h2><pre><code>%s</code></pre>" % html.escape(h["extra"].strip("\n")))
        others = [g for g in h.get("group", []) if g != name]
        if others:
            body.append("<p>Documented together with %s.</p>" % ", ".join(
                '<a href="%s.html"><code>%s</code></a>' % (g, g) for g in others))
        body.append('<p><a href="%s/blob/main/sdk/inc/main.h#L%d">main.h, line %d</a> &middot; '
                    '<a href="%s/blob/main/docs/PLUGINS.md">PLUGINS.md</a> &middot; '
                    '<a href="%s/blob/main/STABILITY.md">STABILITY.md</a></p>' % (REPO, h["line"], h["line"], REPO, REPO))
        desc = first_sentence(summaries.get(name) or text or name)
        (out / "c" / (name + ".html")).write_text(page(
            name + " - ViceHook plugin API", "%s: %s" % (name, desc), BASE + "c/" + name + ".html", "../../",
            " / <code>%s</code>" % html.escape(name), "\n".join(body)), encoding="utf-8")
        written.append("api/c/" + name + ".html")

    # One page per vh function.
    lua_sections = {}
    for name, params, notes in stubs:
        hit = found.get(name) or mentions.get(name)
        sec = hit[0] if hit else None
        heading = (sec["h2"] + (" / " + sec["h3"] if sec and sec["h3"] else "")) if sec else ""
        lua_sections.setdefault(sec["h2"] if sec else "Other", []).append(name)
        body = ["<h1><code>%s(%s)</code></h1>" % (html.escape(name), html.escape(params))]
        if sec:
            since = sec.get("since") or ""
            body.append("<p class=\"dim\">%s%s</p>" % (inline(heading), (". Since " + since + ".") if since else "."))
        if notes:
            body.append("<pre><code>%s</code></pre>" % html.escape("\n".join(notes)))
        if name in found:
            kind, text = found[name][1], found[name][2]
            if kind == "row":
                cells = table_cells(text)
                body.append("<p><code>%s</code></p><p>%s</p>" % (html.escape(cells[0].strip("`")), inline(cells[1])))
            else:
                body.append(markdown(text, shift=1))
        elif hit:
            body.append(markdown(hit[2], shift=1))
        else:
            problems.append("vh function %s is in vh.d.lua but docs/lua-api.md never names it" % name)
        if name == "vh.native":
            body.append('<p>Every native, with a link to each: <a href="../../natives.html">the native database</a>.</p>')
        body.append('<p><a href="%s/blob/main/docs/lua-api.md#%s">lua-api.md</a> &middot; '
                    '<a href="../cookbook.html">the cookbook</a></p>' % (REPO, slug(sec["h2"]) if sec else ""))
        if name in found and found[name][1] == "row":
            desc = first_sentence(table_cells(found[name][2])[1])
        elif name not in found and hit:
            desc = first_sentence(hit[2])
        else:
            desc = first_sentence(heading or name)
        (out / "lua" / lua_file(name)).write_text(page(
            name + " - ViceHook Lua API", "%s: %s" % (name, desc), BASE + "lua/" + lua_file(name), "../../",
            " / <code>%s</code>" % html.escape(name), "\n".join(body)), encoding="utf-8")
        written.append("api/lua/" + lua_file(name))

    # The cookbook.
    cook = (ROOT / "docs/cookbook.md").read_text(encoding="utf-8")
    (out / "cookbook.html").write_text(page(
        "ViceHook Lua cookbook: short GTA VI Lua mods, one job each",
        "Short Lua mods for GTA VI on ViceHook, one job each, every one run by a test.", BASE + "cookbook.html",
        "../", " / cookbook", markdown(cook)), encoding="utf-8")
    written.append("api/cookbook.html")

    # The index.
    body = ["<h1>ViceHook API reference</h1>",
            "<p>Every function ViceHook.dll exports to C and C++ plugins, and every <code>vh</code> function Lua mods "
            "get, each on its own page. Made from the SDK's header and the Lua stubs. %d exports, %d Lua functions."
            "</p>" % (len(exports), len(stubs)),
            "<p>Also: the <a href=\"api/cookbook.html\">Lua cookbook</a>, the <a href=\"natives.html\">native "
            "database</a> (<code>natives.html#NAME</code> links to one native), <a href=\"%s/blob/main/docs/"
            "PLUGINS.md\">writing plugins</a>, <a href=\"%s/blob/main/docs/lua-api.md\">the Lua API</a> and "
            "<a href=\"%s/blob/main/STABILITY.md\">what stays the same</a>.</p>" % (REPO, REPO, REPO),
            "<h2>Plugin exports (C and C++)</h2>"]
    for sec, items in by_section.items():
        body.append("<h3>%s</h3><ul class=\"cols\">%s</ul>" % (html.escape(sec), "".join(
            '<li><a href="api/c/%s.html"><code>%s</code></a> <span class="dim">%s</span></li>'
            % (n, n, "next" if s == "next" else s) for n, s in items)))
    body.append("<h2>Lua functions</h2>")
    for sec, items in lua_sections.items():
        body.append("<h3>%s</h3><ul class=\"cols\">%s</ul>" % (inline(sec), "".join(
            '<li><a href="api/lua/%s"><code>%s</code></a></li>' % (lua_file(n), n) for n in items)))
    (site / "api.html").write_text(page(
        "ViceHook API reference: every GTA VI plugin export and Lua function",
        "Every ViceHook plugin export and Lua vh function for GTA VI mods, one page each, with the cookbook.",
        HOME + "api.html", "./", "", "\n".join(body)), encoding="utf-8")
    written.append("api.html")
    return exports, stubs, written, problems


def inline_header(text):
    """main.h comments name exports in plain text and arguments in capitals; link the exports."""
    s = html.escape(text, quote=False)
    return re.sub(r"`([^`]+)`", r"<code>\1</code>", s)


# ---- Commands -------------------------------------------------------------------------------------------------------

def check():
    with tempfile.TemporaryDirectory() as tmp:
        exports, stubs, written, problems = build(pathlib.Path(tmp))
        out = pathlib.Path(tmp) / "api"
        for name, _, _ in exports:
            if not (out / "c" / (name + ".html")).exists():
                problems.append("no page for export " + name)
        for name, _, _ in stubs:
            if not (out / "lua" / lua_file(name)).exists():
                problems.append("no page for " + name)
    for p in problems:
        print("apidocs: " + p)
    print("apidocs: %d exports, %d vh functions, %d pages, %d problems"
          % (len(exports), len(stubs), len(written), len(problems)))
    print("apidocs check: " + ("FAIL" if problems else "PASS"))
    return 1 if problems else 0


def selftest():
    fails = []

    def expect(what, got, want):
        if got != want:
            fails.append("%s: got %r, want %r" % (what, got, want))

    h = read_header("""// ---- Scripts ----------
// Runs a script.
// Any thread.
VH_API void a(int x);
VH_API void b();

// On its own.
typedef struct S { int n; } S;
// More about S.
VH_API void c(S* s);
VH_API VH_DEPRECATED("use c") int d(void);
// ---- Misc ------
VH_API int e();
""")
    expect("a comment", h["a"]["comment"], "Runs a script. Any thread.")
    expect("b shares a's comment", h["b"]["comment"], "Runs a script. Any thread.")
    expect("a's group", h["a"]["group"], ["a", "b"])
    expect("c comment", h["c"]["comment"], "On its own.")
    expect("c extra holds the typedef", "typedef struct S" in h["c"]["extra"], True)
    expect("deprecated d is read", h["d"]["section"], "Scripts")
    expect("e section", h["e"]["section"], "Misc")
    expect("e no comment", h["e"]["comment"], "")
    expect("exports", read_exports("# x\nfoo  0.1.0  void foo(int a)\nbar  next  int bar()\n"),
           [("foo", "0.1.0", "void foo(int a)"), ("bar", "next", "int bar()")])
    stubs = read_stubs("---@param x number\n---@return integer\nfunction vh.f(x) end\nfunction vh.ui.g() end\n")
    expect("stubs", [s[0] for s in stubs], ["vh.f", "vh.ui.g"])
    expect("stub notes", stubs[0][2], ["@param x number", "@return integer"])
    expect("stub notes reset", stubs[1][2], [])
    found, mentions = lua_docs("## Drawing\n\nSince 0.12.0. Text.\n\n| Function | What |\n|---|---|\n"
                               "| `vh.f(x) -> n` | Does f. Uses `a|b`. |\n\n### `vh.g(y)`\n\nG text, see vh.h(1).\n")
    expect("row found", found["vh.f"][1], "row")
    expect("row since", found["vh.f"][0]["since"], "0.12.0")
    expect("h3 found", found["vh.g"][1], "h3")
    expect("mention", "vh.h" in mentions, True)
    expect("cells keep a bar in code", table_cells("| `a|b` | c |"), ["`a|b`", "c"])
    expect("inline", inline("`x<y` and [t](lua-api.md) **b**"),
           '<code>x&lt;y</code> and <a href="%s/blob/main/docs/lua-api.md">t</a> <strong>b</strong>' % REPO)
    expect("link up", link("../examples/hud"), REPO + "/blob/main/examples/hud")
    md = markdown("# T\n\nA `b`.\n\n```lua\nx = 1 < 2\n```\n\n- one\n- two\n")
    expect("markdown", md, '<h1 id="t">T</h1>\n<p>A <code>b</code>.</p>\n<pre><code class="language-lua">x = 1 &lt; 2'
           '</code></pre>\n<ul><li>one</li><li>two</li></ul>')
    for f in fails:
        print("apidocs selftest FAIL: " + f)
    print("apidocs selftest: " + ("FAIL" if fails else "PASS"))
    return 1 if fails else 0


def main(argv):
    if argv[:1] == ["selftest"]:
        return selftest()
    if argv[:1] == ["check"]:
        return check()
    out = pathlib.Path(argv[0]) if argv else ROOT / "build" / "site"
    exports, stubs, written, problems = build(out)
    for p in problems:
        print("apidocs: " + p)
    print("apidocs: wrote %d pages to %s" % (len(written), out))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
