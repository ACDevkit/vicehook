"""Checks that every language file in lang/ has an entry for every English text ViceMenu translates, no stale ones, the
same format specifiers in the same order, and its header lines.

  python tools/langcheck.py            exit 1 and list what is missing, stale or wrong, file by file
  python tools/langcheck.py --missing  print only the missing texts, file: text, one per line
  python tools/langcheck.py --list     print every English text, one per line (to translate)

The texts are the string literals menu/menu.cpp (and the page files it includes, menu/pages/*.cpp) passes to tr, trf, notify, notifyf and the item builders (action,
toggle, choice, link, info, buildKeyPage), the option-name arrays it passes to names(), the Looks slot titles, and
the accent and layout names in menu/theme.h, and the page titles and item labels of the Lua mods built into ViceMenu
(menu/mods/*/main.lua).
"""
import glob
import os
import re
import sys

src = open('menu/menu.cpp', encoding='utf-8').read()
for f in sorted(glob.glob('menu/pages/*.cpp')):  # the page files menu.cpp includes
    src += open(f, encoding='utf-8').read()
want = set()
lit = r'"((?:[^"\\]|\\.)*)"'
for fn in ('tr', 'trf', 'notify', 'notifyf', 'action', 'toggle', 'choice', 'link', 'info', 'stepper'):
    want |= set(re.findall(r'\b%s\(%s' % (fn, lit), src))
for m in re.finditer(r'buildKeyPage\(\w+, %s, \w+, %s\)' % (lit, lit), src):
    want |= {m.group(1), m.group(2)}
for m in re.finditer(r'\b(?:notifyf|info)\(\w+ \? %s : %s' % (lit, lit), src):
    want |= {m.group(1), m.group(2)}
for arr in re.findall(r'names\((\w+),', src):
    body = re.search(r'%s\[\] = \{(.*?)\};' % arr, src, re.S).group(1)
    want |= set(re.findall(lit, body))
looks = re.search(r'kLooks\[\] = \{(.*?)\};', open('menu/spawnlist.h', encoding='utf-8').read()).group(1)
want |= set(re.findall(r'\{%s, 0x' % lit, looks))
perf = re.search(r'kPerf\[\] = \{(.*?)\};', open('menu/perflist.h', encoding='utf-8').read()).group(1)
want |= set(re.findall(r'\{%s, 0x' % lit, perf))
wl = open('menu/weaponlist.h', encoding='utf-8').read()
want |= set(re.findall(r'\{%s, kW\d+' % lit, re.search(r'kWeapons\[\] = \{(.*?)\};', wl).group(1)))
for m in re.finditer(r'kLoadoutPresets\[\] = \{(.*?)\};', src, re.S):  # Weapons > Loadouts' preset names
    want |= set(re.findall(r'\{%s, \{' % lit, m.group(1)))
sl = open('menu/scenariolist.h', encoding='utf-8').read()  # Animations' category titles
want |= set(re.findall(r'\{%s, kScen_' % lit, sl))
# The Lua mods built into ViceMenu (menu/mods/): their page titles and item labels go through tr too
for f in sorted(glob.glob('menu/mods/*/main.lua')):
    lua = open(f, encoding='utf-8').read()
    want |= set(re.findall(r'(?:vh\.page|:action|:toggle|:choice)\(%s' % lit, lua))
st = open('menu/settings.h', encoding='utf-8').read()  # the Keys page's names of the menu keys
want |= set(re.findall(lit, re.search(r'kKeyTitle\[K_COUNT\] = \{(.*?)\};', st, re.S).group(1)))
want |= set(re.findall(lit, re.search(r'kWhen\[3\] = \{(.*?)\};', st, re.S).group(1)))
theme = open('menu/theme.h', encoding='utf-8').read()  # Misc's accent presets and layouts, by name
want |= set(re.findall(r'\{%s, 0x' % lit, re.search(r'kPresets\[\] = \{(.*?)\};', theme, re.S).group(1)))
want |= set(re.findall(r'\{%s, \d' % lit, re.search(r'kLayouts\[\] = \{(.*?)\};', theme, re.S).group(1)))
helpH = open('menu/help.h', encoding='utf-8').read()  # the help line's texts, by row (the rows' names are elsewhere)
want |= {h for _, h in re.findall(r'\{%s,\s*%s\}' % (lit, lit), re.search(r'kHelp\[\] = \{(.*?)\n\};', helpH, re.S).group(1))}
want = {w.replace('\\"', '"') for w in want if re.search('[A-Za-z]', w)}

want = {w.replace('\\\\', '\x00').replace('\x00', '\\') for w in want}  # C's \\ is one backslash in the files

if '--list' in sys.argv:  # every English text, one a line, for translating
    print('\n'.join(sorted(want)))
    sys.exit(0)

# Each language is a file in lang/: "# key: value" header lines (language, code, machine-made), then the English text,
# a tab and the translation on each line.
spec = r'%[-+ 0#]*\d*(?:\.\d+)?(?:ll|l|z|h)?[diouxXfFeEgGsc%]'
failed = False
files = sorted(glob.glob('lang/*.txt'))
if not files:
    print('no language files in lang/')
    sys.exit(1)
for path in files:
    head, pairs, junk = {}, [], 0
    for line in open(path, encoding='utf-8').read().split('\n'):
        if line.startswith('#'):
            if ':' in line:
                k, v = line[1:].split(':', 1)
                head[k.strip()] = v.strip()
        elif line.strip():
            if line.count('\t') != 1:
                junk += 1
                continue
            pairs.append(tuple(line.split('\t')))
    have = {e for e, _ in pairs}
    missing, stale = sorted(want - have), sorted(have - want)
    bad_spec = [e for e, z in pairs if re.findall(spec, e) != re.findall(spec, z)]
    empty = [e for e, z in pairs if not z.strip()]
    no_head = [k for k in ('language', 'code', 'machine-made') if k not in head]
    if '--missing' in sys.argv:
        print('\n'.join('%s: %s' % (path, w) for w in missing))
        continue
    for w in missing:
        print('%s: missing: %s' % (path, w))
    for w in stale:
        print('%s: stale: %s' % (path, w))
    for w in bad_spec:
        print('%s: format specifiers differ: %s' % (path, w))
    for w in empty:
        print('%s: empty: %s' % (path, w))
    for k in no_head:
        print('%s: no "# %s:" line' % (path, k))
    if os.path.basename(path)[:-4] != head.get('code'):
        print('%s: its "# code:" is %s, not its file name' % (path, head.get('code')))
        failed = True
    if junk:
        print('%s: %d lines without exactly one tab' % (path, junk))
    failed |= bool(missing or stale or bad_spec or empty or no_head or junk)
    print('%s: %d texts, %d missing, %d stale' % (path, len(want), len(missing), len(stale)))
sys.exit(1 if failed else 0)
