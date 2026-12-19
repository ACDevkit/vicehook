"""vicehook-bundle.json: what a launcher needs to install a ViceHook release, written by tools/release.ps1 next to the
release zip (docs/LAUNCHERS.md says how a launcher uses it).

    python tools/bundle.py write VERSION ZIP OUT.json   the zip's and each file's SHA-256 and size, and where they go
    python tools/bundle.py check OUT.json ZIP           fail unless the bundle matches the zip, byte for byte
    python tools/bundle.py selftest                     check passes on a bundle it wrote, fails on a changed zip

The latest release's bundle is always at https://github.com/0x000NULL/vicehook/releases/latest/download/vicehook-bundle.json
"""
import hashlib
import json
import os
import sys
import tempfile
import zipfile

REPO = '0x000NULL/vicehook'
GAME_BUILDS = ['1.0.2.1']  # the game builds this release was tested on (docs/COMPAT.md)
# What a launcher copies, from the zip, into the layer's mods folder; the rest of the zip is docs and the installers
INSTALL = ['bin/ViceHook.dll', 'bin/ViceMenu.asi', 'bin/ViceLua.asi', 'bin/ViceLuau.asi']


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def write(version, zip_path, out):
    data = open(zip_path, 'rb').read()
    name = os.path.basename(zip_path)
    with zipfile.ZipFile(zip_path) as z:
        files = []
        for path in INSTALL:
            b = z.read(path)
            files.append({'path': path, 'to': 'mods/' + path.split('/')[-1], 'sha256': sha256(b), 'size': len(b)})
    bundle = {
        'schema': 1,
        'name': 'ViceHook',
        'version': version,
        'game_builds': GAME_BUILDS,
        'zip': {'name': name, 'size': len(data), 'sha256': sha256(data),
                'url': f'https://github.com/{REPO}/releases/download/v{version}/{name}'},
        'files': files,
        'verify': f'gh attestation verify <file> --repo {REPO}',
        'docs': f'https://github.com/{REPO}/blob/v{version}/docs/LAUNCHERS.md',
    }
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        json.dump(bundle, f, indent=2)
        f.write('\n')


def check(bundle_path, zip_path):
    """The problems found, one line each; none when the bundle matches the zip."""
    b = json.load(open(bundle_path, encoding='utf-8'))
    data = open(zip_path, 'rb').read()
    bad = []
    if b.get('schema') != 1:
        bad.append(f'schema {b.get("schema")}, not 1')
    z = b.get('zip', {})
    if z.get('name') != os.path.basename(zip_path):
        bad.append(f'the zip is {os.path.basename(zip_path)}, the bundle names {z.get("name")}')
    if z.get('sha256') != sha256(data) or z.get('size') != len(data):
        bad.append('the zip\'s SHA-256 or size differs from the bundle\'s')
    if not str(z.get('url', '')).endswith(f'/v{b.get("version")}/{z.get("name")}'):
        bad.append(f'the URL {z.get("url")} is not this version\'s zip')
    with zipfile.ZipFile(zip_path) as zf:
        names = set(zf.namelist())
        listed = [f.get('path') for f in b.get('files', [])]
        if sorted(listed) != sorted(INSTALL):
            bad.append(f'the bundle lists {listed}, not {INSTALL}')
        for f in b.get('files', []):
            if f.get('path') not in names:
                bad.append(f'{f.get("path")} is not in the zip')
                continue
            d = zf.read(f['path'])
            if f.get('sha256') != sha256(d) or f.get('size') != len(d):
                bad.append(f'{f["path"]}: its SHA-256 or size differs from the bundle\'s')
    return bad


def selftest():
    with tempfile.TemporaryDirectory() as t:
        zp = os.path.join(t, 'ViceHook-9.9.9-windows-x64.zip')
        with zipfile.ZipFile(zp, 'w') as z:
            z.writestr('bin/ViceHook.dll', b'hook')
            z.writestr('bin/ViceMenu.asi', b'menu')
            z.writestr('bin/ViceLua.asi', b'lua')
            z.writestr('bin/ViceLuau.asi', b'luau')
            z.writestr('README.md', b'readme')
        out = os.path.join(t, 'vicehook-bundle.json')
        write('9.9.9', zp, out)
        ok = check(out, zp) == []
        print(('pass' if ok else 'FAIL') + ' a bundle it wrote matches its zip')
        with zipfile.ZipFile(zp, 'w') as z:  # the same name, other bytes
            z.writestr('bin/ViceHook.dll', b'other')
            z.writestr('bin/ViceMenu.asi', b'menu')
            z.writestr('bin/ViceLua.asi', b'lua')
            z.writestr('bin/ViceLuau.asi', b'luau')
        problems = check(out, zp)
        changed = any('ViceHook.dll' in p for p in problems) and any('zip\'s SHA-256' in p for p in problems)
        print(('pass' if changed else 'FAIL') + ' a changed zip and a changed DLL are found')
        b = json.load(open(out))
        b['zip']['url'] = b['zip']['url'].replace('v9.9.9', 'v9.9.8')
        json.dump(b, open(out, 'w'))
        with zipfile.ZipFile(zp, 'w') as z:
            z.writestr('bin/ViceHook.dll', b'hook')
            z.writestr('bin/ViceMenu.asi', b'menu')
            z.writestr('bin/ViceLua.asi', b'lua')
            z.writestr('bin/ViceLuau.asi', b'luau')
            z.writestr('README.md', b'readme')
        url = any('URL' in p for p in check(out, zp))
        print(('pass' if url else 'FAIL') + ' a URL of another version is found')
        return ok and changed and url


if __name__ == '__main__':
    cmd = sys.argv[1] if len(sys.argv) > 1 else ''
    if cmd == 'write' and len(sys.argv) == 5:
        write(sys.argv[2], sys.argv[3], sys.argv[4])
        print(f'{sys.argv[4]}: version {sys.argv[2]}, {len(INSTALL)} files')
    elif cmd == 'check' and len(sys.argv) == 4:
        problems = check(sys.argv[2], sys.argv[3])
        for p in problems:
            print('FAIL ' + p)
        print('PASS: the bundle matches the zip' if not problems else f'FAIL: {len(problems)} problem(s)')
        sys.exit(1 if problems else 0)
    elif cmd == 'selftest':
        sys.exit(0 if selftest() else 1)
    else:
        print(__doc__)
        sys.exit(2)
