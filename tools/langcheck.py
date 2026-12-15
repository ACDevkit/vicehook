"""Checks that menu/lang_zh.h has an entry for every English text ViceMenu translates, and no stale ones.

  python tools/langcheck.py            exit 1 and list what is missing or stale
  python tools/langcheck.py --missing  print only the missing texts, one per line (to translate)

The texts are the string literals menu/menu.cpp passes to tr, trf, notify, notifyf and the item builders (action,
toggle, choice, link, info, buildKeyPage), the option-name arrays it passes to names(), and the Looks slot titles.
"""
import re
import sys

src = open('menu/menu.cpp', encoding='utf-8').read()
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
st = open('menu/settings.h', encoding='utf-8').read()  # the Keys page's names of the menu keys
want |= set(re.findall(lit, re.search(r'kKeyTitle\[K_COUNT\] = \{(.*?)\};', st, re.S).group(1)))
want = {w.replace('\\"', '"') for w in want if re.search('[A-Za-z]', w)}

table = open('menu/lang_zh.h', encoding='utf-8').read()
pairs = [(e.replace('\\"', '"'), z) for e, z in re.findall(r'\{%s,\s*%s\}' % (lit, lit), table)]
have = {e for e, _ in pairs}
spec = r'%[-+ 0#]*\d*(?:\.\d+)?(?:ll|l|z|h)?[diouxXfFeEgGsc%]'
bad_spec = [e for e, z in pairs if re.findall(spec, e) != re.findall(spec, z)]
missing, stale = sorted(want - have), sorted(have - want)
if '--missing' in sys.argv:
    print('\n'.join(missing))
    sys.exit(0)
for w in missing:
    print('missing:', w)
for w in stale:
    print('stale:', w)
for w in bad_spec:
    print('format specifiers differ:', w)
print('%d texts, %d missing, %d stale' % (len(want), len(missing), len(stale)))
sys.exit(1 if missing or stale or bad_spec else 0)
