"""ViceHook's interface as a list: sdk/abi/exports.txt, one line per export, `name  since  declaration`, and
sdk/abi/natives.txt, one line per native name natives.h has had, `NAMESPACE::NAME  id`.

    python tools/abi.py write            rewrite it from sdk/inc/main.h (the first release of each from the release tags in HEAD's history)
    python tools/abi.py check [DLL]      fail when a listed export is gone from main.h or its declaration changed, when
                                         main.h has an export the list lacks, or (with DLL) the DLL doesn't export one;
                                         and when a listed native name is gone from natives.h or calls another id
    python tools/abi.py selftest         check that check fails for a removed line and for a changed declaration

A line is never removed or changed: that is the promise in STABILITY.md. A new export gets a line (`write` adds it,
with the next version as its first). A renamed native keeps its old name: tools/gen_natives.py writes it as an alias.
"""
import os
import re
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIST = os.path.join(ROOT, 'sdk', 'abi', 'exports.txt')
HEADER = os.path.join(ROOT, 'sdk', 'inc', 'main.h')
NATIVES_LIST = os.path.join(ROOT, 'sdk', 'abi', 'natives.txt')
NATIVES_H = os.path.join(ROOT, 'sdk', 'inc', 'natives.h')
NATIVE = re.compile(r'static inline \w+ (\w+)\(.*?invoke<\w+>\((0x[0-9A-F]+)ull')
DECL = re.compile(r'^VH_API\s+([^;{]*?\b(\w+)\s*\([^;]*\))\s*;', re.S | re.M)


def declarations(text):
    """name -> its declaration with the whitespace collapsed, in header order."""
    out = {}
    text = re.sub(r'VH_DEPRECATED\("[^"]*"\)\s*', '', text)  # marks an export retired; that is not a change to it
    for m in DECL.finditer(text):
        out[m.group(2)] = ' '.join(m.group(1).split())
    return out


def native_names(text):
    """NAMESPACE::NAME -> id, for every wrapper in natives.h (aliases included)."""
    out, ns = {}, ''
    for line in text.split('\n'):
        m = re.match(r'namespace (\w+) \{', line)
        if m:
            ns = m.group(1)
        m = NATIVE.search(line)
        if m:
            out[f'{ns}::{m.group(1)}'] = m.group(2)
    return out


def read_natives(path=NATIVES_LIST):
    if not os.path.exists(path):
        return {}
    rows = (l.split() for l in open(path, encoding='utf-8') if l.strip() and not l.startswith('#'))
    return {r[0]: r[1] for r in rows}


def check_natives(text, listed):
    have = native_names(text)
    problems = []
    for name, nid in listed.items():
        if name not in have:
            problems.append(f'native {name} ({nid}) is gone from natives.h: a name is never removed '
                            '(tools/gen_natives.py keeps a renamed one as an alias)')
        elif have[name] != nid:
            problems.append(f'native {name} calls {have[name]}, listed as {nid}')
    for name in have:
        if name not in listed:
            problems.append(f'native {name} is in natives.h but not in sdk/abi/natives.txt: run python tools/abi.py write')
    return problems


def first_versions():
    tags = subprocess.check_output(['git', 'tag', '--merged', 'HEAD', '--sort=v:refname'], cwd=ROOT, text=True).split()
    first = {}
    for t in tags:
        if not re.fullmatch(r'v\d+\.\d+\.\d+', t):
            continue
        try:
            h = subprocess.check_output(['git', 'show', f'{t}:sdk/inc/main.h'], cwd=ROOT, text=True,
                                        stderr=subprocess.DEVNULL)
        except subprocess.CalledProcessError:
            continue
        for name in declarations(h):
            first.setdefault(name, t[1:])
    return first


def read_list(path=LIST):
    rows = []
    for line in open(path, encoding='utf-8'):
        line = line.rstrip('\n')
        if not line or line.startswith('#'):
            continue
        name, since, decl = line.split('  ', 2)
        rows.append((name, since, decl.strip()))
    return rows


def write():
    decls = declarations(open(HEADER, encoding='utf-8').read())
    first = first_versions()
    old = {n: s for n, s, _ in read_list()} if os.path.exists(LIST) else {}
    with open(LIST, 'w', encoding='utf-8', newline='\n') as f:
        f.write('# ViceHook.dll\'s exports: name, first release, declaration (sdk/inc/main.h). Made by tools/abi.py write.\n'
                '# A line is never removed or changed (STABILITY.md); CI fails when one is.\n')
        for name, decl in decls.items():
            f.write(f'{name}  {old.get(name) or first.get(name, "next")}  {decl}\n')
    with open(os.path.join(ROOT, 'sdk', 'conformance', 'exports.inc'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('// Made by tools/abi.py write from sdk/abi/exports.txt. Do not edit.\n'
                'struct ExportLine { const char* name; const char* since; };\n'
                'inline const ExportLine kExports[] = {\n')
        for name, _, _ in read_list():
            since = next(s for n, s, _ in read_list() if n == name)
            f.write(f'    {{"{name}", "{since}"}},\n')
        f.write('};\n')
    listed = read_natives()
    for name, nid in native_names(open(NATIVES_H, encoding='utf-8').read()).items():
        listed.setdefault(name, nid)
    with open(NATIVES_LIST, 'w', encoding='utf-8', newline='\n') as f:
        f.write('# Every native name sdk/inc/natives.h has had, with the id it calls. Made by tools/abi.py write.\n'
                '# A line is never removed or changed (STABILITY.md): a renamed native keeps its old name as an alias.\n')
        for name in sorted(listed):
            f.write(f'{name}  {listed[name]}\n')
    print(f'{len(decls)} exports, {len(listed)} native names')


def dll_exports(path):
    data = open(path, 'rb').read()
    pe = struct.unpack_from('<I', data, 0x3C)[0]
    nsec = struct.unpack_from('<H', data, pe + 6)[0]
    opt = pe + 24
    opt_size = struct.unpack_from('<H', data, pe + 20)[0]
    exp_rva = struct.unpack_from('<I', data, opt + 112)[0]  # PE32+: data directory 0
    secs = [struct.unpack_from('<8sIIII', data, opt + opt_size + 40 * i) for i in range(nsec)]

    def off(rva):
        for _, vsize, va, rsize, raw in secs:
            if va <= rva < va + max(vsize, rsize):
                return rva - va + raw
        raise ValueError(hex(rva))
    if not exp_rva:
        return set()
    e = off(exp_rva)
    count, names_rva = struct.unpack_from('<I', data, e + 24)[0], struct.unpack_from('<I', data, e + 32)[0]
    out = set()
    for i in range(count):
        p = off(struct.unpack_from('<I', data, off(names_rva) + 4 * i)[0])
        out.add(data[p:data.index(b'\0', p)].decode())
    return out


def check(header_text, rows, dll=None):
    problems = []
    decls = declarations(header_text)
    listed = {n for n, _, _ in rows}
    names = [n for n, _, _ in rows]
    for name in sorted({n for n in names if names.count(n) > 1}):
        problems.append(f'{name} is listed {names.count(name)} times (a merge kept both lines?): run python tools/abi.py write')
    for name, since, decl in rows:
        if name not in decls:
            problems.append(f'{name} (since {since}) is listed but no longer in main.h: an export is never removed')
        elif decls[name] != decl:
            problems.append(f'{name} changed: listed as "{decl}", main.h has "{decls[name]}"')
    for name in decls:
        if name not in listed:
            problems.append(f'{name} is in main.h but not in sdk/abi/exports.txt: run python tools/abi.py write')
    if dll:
        have = dll_exports(dll)
        for name, _, _ in rows:
            if name not in have:
                problems.append(f'{name} is listed but {os.path.basename(dll)} does not export it')
    return problems


def main(argv):
    if argv[:1] == ['write']:
        return write() or 0
    if argv[:1] == ['check']:
        problems = check(open(HEADER, encoding='utf-8').read(), read_list(), argv[1] if len(argv) > 1 else None)
        problems += check_natives(open(NATIVES_H, encoding='utf-8').read(), read_natives())
        for p in problems:
            print('FAIL ' + p)
        print(f'{"FAIL" if problems else "PASS"}: {len(read_list())} exports and {len(read_natives())} native names listed')
        return 1 if problems else 0
    if argv[:1] == ['selftest']:
        text, rows = open(HEADER, encoding='utf-8').read(), read_list()
        ok = not check(text, rows)
        name, _, decl = rows[0]
        removed = re.sub(r'VH_API[^;]*\b' + name + r'\s*\([^;]*\);', '', text, count=1)
        changed = text.replace(decl.split('(')[0] + '(', decl.split('(')[0] + '(int extra, ', 1)
        retired = text.replace('VH_API ' + decl.split('(')[0], 'VH_API VH_DEPRECATED("use another") ' + decl.split('(')[0], 1)
        cases = [('an export removed from main.h fails', bool(check(removed, rows))),
                 ('an export marked VH_DEPRECATED passes', retired != text and not check(retired, rows)),
                 ('a changed declaration fails', bool(check(changed, rows))),
                 ('an export main.h has but the list lacks fails', bool(check(text, rows[1:]))),
                 ('an export listed twice fails', bool(check(text, rows + rows[:1]))),
                 ('the list as it is passes', ok)]
        ntext, nlisted = open(NATIVES_H, encoding='utf-8').read(), read_natives()
        first = next(iter(nlisted)).split('::')[1]
        cases += [('a native name removed from natives.h fails',
                   bool(check_natives(re.sub(r'.*\b' + first + r'\(.*\n', '', ntext, count=1), nlisted))),
                  ('the native list as it is passes', not check_natives(ntext, nlisted))]
        for what, good in cases:
            print(('pass ' if good else 'FAIL ') + what)
        return 0 if all(g for _, g in cases) else 1
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
