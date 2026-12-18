"""Builds the native database page for the site: one static HTML file, searchable by name and hash,
from data/natives-<build>.json (the GTA VI NativeDB). CMake runs it again whenever that file changes.

Every native is a table row in the HTML itself, so search engines and AI crawlers that run no script read the
whole list; the script only filters the rows.

    python tools/nativedb_page.py [OUT]      (default build/natives.html)
"""
import html
import json
import os
import pathlib
import subprocess
import sys
from collections import Counter
from datetime import date

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = pathlib.Path(os.environ.get("VICEHOOK_NATIVES") or ROOT / "data" / "natives-1794606036.json")  # newbuild.ps1 sets it
SITE = "https://projects.ethanaldrich.net"
URL = SITE + "/vicehook/natives.html"
IMAGE = SITE + "/vicehook/social-preview.png"
SHVI = "https://github.com/modpapi/scripthook-vi"
REPO = "https://github.com/0x000NULL/vicehook"
AUTHOR = {"@type": "Person", "name": "Ethan Aldrich", "url": "https://ethanaldrich.org",
          "sameAs": ["https://github.com/0x000NULL"]}

PAGE = """<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{title}</title>
<meta name="description" content="{desc}">
<link rel="canonical" href="{url}">
<link rel="icon" href="/favicon.svg" type="image/svg+xml">
<meta property="og:site_name" content="projects.ethanaldrich.net">
<meta property="og:title" content="{title}">
<meta property="og:type" content="website">
<meta property="og:url" content="{url}">
<meta property="og:description" content="{desc}">
<meta property="og:image" content="{image}">
<meta name="twitter:card" content="summary_large_image">
{ld}
<style>
:root {{ color-scheme: light dark; --fg: #1b1b1b; --bg: #fff; --dim: #666; --line: #ddd; --hi: #f3f3f3; }}
@media (prefers-color-scheme: dark) {{ :root {{ --fg: #e6e6e6; --bg: #141414; --dim: #9a9a9a; --line: #333; --hi: #1f1f1f; }} }}
body {{ margin: 0 auto; max-width: 72rem; padding: 1rem; font: 15px/1.45 system-ui, sans-serif; color: var(--fg); background: var(--bg); }}
h1 {{ font-size: 1.4rem; margin: .2rem 0; }}
h2 {{ font-size: 1.1rem; margin: 1.4rem 0 .4rem; }}
p, dd {{ margin: .4rem 0; }}
dt {{ font-weight: 600; margin-top: .6rem; }}
dd {{ margin-left: 0; }}
a {{ color: inherit; }}
.dim, nav {{ color: var(--dim); }}
input {{ width: 100%; box-sizing: border-box; font: inherit; padding: .5rem .6rem; margin: .6rem 0; border: 1px solid var(--line); border-radius: 4px; background: var(--bg); color: var(--fg); }}
table {{ width: 100%; border-collapse: collapse; font: 13px/1.4 ui-monospace, Consolas, monospace; }}
th, td {{ text-align: left; padding: .25rem .5rem; border-bottom: 1px solid var(--line); vertical-align: top; }}
tbody tr:hover {{ background: var(--hi); }}
td:first-child {{ word-break: break-all; }}
ul.ns {{ columns: 14rem; padding-left: 1.2rem; font-size: 14px; }}
</style>
</head>
<body>
<nav><a href="/">projects.ethanaldrich.net</a> / <a href="/vicehook/">vicehook</a> / natives.html</nav>
<main>
<h1>GTA 6 native database</h1>
<p><strong id="count">{count_text} natives</strong> of GTA VI (GTA 6), Xbox Series build {version} ({exe}).
{named_text} have a name; the rest are listed by their hash. Each row gives the native's namespace and name, its
64-bit hash, its parameters, what it returns, and how far its name is checked. Updated {updated}.</p>
<p class="dim">From the GTA VI NativeDB of <a href="{shvi}">ScriptHook VI</a> (CC BY 4.0). Published by
<a href="/vicehook/">ViceHook</a>, the GTA VI script hook, which calls these natives from C++ plugins and Lua
mods.</p>

<label for="q" class="dim">Search by name (<code>set_entity_health</code>, <code>ENTITY::</code>) or hash
(<code>0x742054EA53D89812</code>, or part of one). A link to one native:
<code>natives.html#ENTITY::GET_ENTITY_COORDS</code>.</label>
<input id="q" type="search" autocomplete="off" spellcheck="false" autofocus placeholder="Name or hash">
<p id="status" class="dim" aria-live="polite">{count_text} natives</p>
<table>
<caption class="dim">GTA VI natives, build {version}, by namespace</caption>
<thead><tr><th>Name</th><th>Hash</th><th>Parameters</th><th>Returns</th><th>Name checked</th></tr></thead>
<tbody id="rows">
{rows}
</tbody>
</table>

<h2>Namespaces</h2>
<ul class="ns">
{namespaces}
</ul>

<h2>Questions</h2>
<dl>
{faq}
</dl>
</main>
<script>
const q = document.getElementById("q"), status = document.getElementById("status");
const rows = [...document.getElementById("rows").rows].map(r => [r, r.cells[0].textContent.toUpperCase(), r.cells[1].textContent.slice(2)]);
function show(exact) {{
  const s = q.value.trim().toUpperCase(), h = s.replace(/^0X/, "");
  const byHash = h !== "" && /^[0-9A-F]+$/.test(h);
  // A link (natives.html#ENTITY::GET_ENTITY_COORDS, #GET_ENTITY_COORDS or #0x...) shows that one native when it
  // names one exactly; typing in the box always searches.
  const one = exact && rows.some(([, name, hash]) => name === s || name.endsWith("::" + s) || hash === h);
  let n = 0, first = null;
  for (const [r, name, hash] of rows) {{
    const hit = !s || (one ? name === s || name.endsWith("::" + s) || hash === h
                           : name.includes(s) || (byHash && hash.includes(h)));
    r.hidden = !hit;
    n += hit;
    if (hit && !first) first = r;
  }}
  status.textContent = s ? n.toLocaleString("en") + " of " + rows.length.toLocaleString("en") + " match"
                         : rows.length.toLocaleString("en") + " natives";
  if (one && first) first.scrollIntoView({{block: "center"}});
}}
function fromHash() {{ q.value = decodeURIComponent(location.hash.slice(1)); show(true); }}
q.addEventListener("input", () => {{
  show();
  history.replaceState(null, "", q.value.trim() ? "#" + encodeURIComponent(q.value.trim()) : location.pathname);
}});
addEventListener("hashchange", fromHash);
if (location.hash) fromHash();
</script>
</body>
</html>
"""


def updated():
    """The date the NativeDB last changed in git, or today outside a checkout."""
    try:
        out = subprocess.run(["git", "log", "-1", "--format=%cs", "--", str(SRC)], cwd=ROOT,
                             capture_output=True, text=True, timeout=30).stdout.strip()
    except OSError:
        out = ""
    return out or date.today().isoformat()


def faq(count, named, bound_note, verified):
    return [
        ("How many natives does GTA 6 have?",
         f"The NativeDB knows {count:,} natives in GTA VI's Xbox Series build v1.0.2.1, and {named:,} of them have a "
         f"name. {bound_note}"),
        ("What is a native hash in GTA 6?",
         "GTA VI has no name hashes as GTA V does. Each native's handler carries its own 64-bit id, and that id is "
         "the hash this page lists. ViceHook binds natives by these ids at start, so no address is hard-coded."),
        ("Are these the official native names?",
         f"No. Rockstar publishes no native names. The names come from the GTA VI NativeDB of ScriptHook VI. Only "
         f"the {verified} natives marked verified were checked in game. Corroborated names match the code layout. "
         "Inferred names are worked out from the layout and the signature. Guide names have not been checked at "
         "all."),
        ("How do I call a GTA 6 native?",
         "With ViceHook: from a C++ plugin through natives.h in the SDK, as NAMESPACE::NAME(...), or from a Lua mod "
         "as vh.native(\"NAMESPACE::NAME\", ...). Arguments and results are 8-byte cells; an entity and a vector3 "
         "take two cells each."),
    ]


def build(db, when):
    natives = db["natives"]
    data = sorted(((v["namespace"], name, v["id"][2:].upper(), ", ".join(v["params"]), v["ret"] or "void",
                    v["confidence"]) for name, v in natives.items()))
    count = len(data)
    named = sum(1 for d in data if not d[1].startswith("_0x"))
    verified = sum(1 for d in data if d[5].startswith("verified"))
    b = db["build"]
    e = html.escape
    title = f"GTA 6 Native Database: all {count:,} GTA VI natives by name and hash"
    desc = (f"Search all {count:,} GTA 6 (GTA VI) script natives by name or hash, with namespace, parameters, "
            f"return type and how far each name is checked. Build {b['version']}.")
    assert len(title) <= 70 and len(desc) <= 160, (len(title), len(desc))  # what search results show
    questions = faq(count, named, "ViceHook finds 6,820 of them in the running game.", verified)
    ld = [
        {"@context": "https://schema.org", "@type": "Dataset", "name": "GTA 6 native database",
         "alternateName": ["GTA VI NativeDB", "GTA 6 natives list"], "description": desc, "url": URL,
         "keywords": ["GTA 6", "GTA VI", "natives", "native database", "NativeDB", "script hook", "modding"],
         "license": "https://creativecommons.org/licenses/by/4.0/", "isAccessibleForFree": True,
         "isBasedOn": SHVI, "creator": AUTHOR, "dateModified": when, "inLanguage": "en",
         "isPartOf": {"@type": "SoftwareApplication", "name": "ViceHook", "url": SITE + "/vicehook/",
                      "codeRepository": REPO},
         "variableMeasured": ["namespace", "name", "64-bit hash", "parameters", "return type", "name confidence"],
         "size": f"{count} natives", "image": IMAGE},
        {"@context": "https://schema.org", "@type": "BreadcrumbList", "itemListElement": [
            {"@type": "ListItem", "position": i + 1, "name": n, "item": u} for i, (n, u) in enumerate(
                [("projects.ethanaldrich.net", SITE + "/"), ("ViceHook", SITE + "/vicehook/"),
                 ("GTA 6 native database", URL)])]},
        {"@context": "https://schema.org", "@type": "FAQPage", "mainEntity": [
            {"@type": "Question", "name": qn, "acceptedAnswer": {"@type": "Answer", "text": a}}
            for qn, a in questions]},
    ]
    page = PAGE.format(
        title=e(title), desc=e(desc), url=URL, image=IMAGE, shvi=SHVI, updated=when,
        count_text=f"{count:,}", named_text=f"{named:,}", version=e(b["version"]), exe=e(b["exe"]),
        # "<" escaped so no text can end the <script> block
        ld="\n".join('<script type="application/ld+json">' + json.dumps(x, ensure_ascii=False).replace("<", "\\u003c")
                     + "</script>" for x in ld),
        # optional end tags left out: about a fifth of the page's size
        rows="\n".join(f"<tr><td>{e(ns)}::{e(n)}<td>0x{h}<td>{e(p) or 'none'}<td>{e(r)}<td>{e(c)}"
                       for ns, n, h, p, r, c in data),
        namespaces="\n".join(f'<li><a href="#{e(ns)}::">{e(ns)}</a> ({k:,})'
                             for ns, k in sorted(Counter(d[0] for d in data).items())),
        faq="\n".join(f"<dt>{e(qn)}</dt><dd>{e(a)}</dd>" for qn, a in questions))
    return page, count


def main():
    out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build" / "natives.html"
    page, count = build(json.loads(SRC.read_text(encoding="utf-8")), updated())
    assert f"{count:,} natives" in page and page.count("<tr><td>") == count, "every native is on the page"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(page, encoding="utf-8", newline="\n")
    print(f"{out}: {count:,} natives")


if __name__ == "__main__":
    main()
