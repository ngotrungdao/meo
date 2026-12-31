"""Record an existing offline GUI SDK directory for explicit Meow registration.
Does not download, build, move packages, install or promote any compiler.
"""
import argparse
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, required=True, help='Prepared kit directory containing vendor/ and LICENSE')
    parser.add_argument('--host', required=True)
    a = parser.parse_args()
    root = a.root.resolve(strict=True)
    profile = json.loads((ROOT/'meow/catalogue/gui-profiles.json').read_text(encoding='utf-8'))['profiles'][a.host]
    required = [root/'LICENSE', *sorted((root/'vendor').rglob('*'))]
    files = {}
    for source in required:
        if source.is_symlink() or getattr(source, 'is_junction', lambda: False)():
            raise ValueError('linked SDK input: ' + str(source))
        if source.is_dir():
            continue
        if not source.is_file():
            raise ValueError('missing SDK input: ' + str(source))
        if source.stat().st_size > 268435456:
            raise ValueError('SDK file limit')
        files[source.relative_to(root).as_posix()] = hashlib.sha256(source.read_bytes()).hexdigest()
    if len(files) > 4096 or not any(name.startswith('vendor/nuklear_sdl/src/') for name in files):
        raise ValueError('incomplete GUI SDK or asset-count limit')
    for name in profile['runtime_files']:
        if name not in files:
            raise ValueError('missing runtime: ' + name)
    manifest = root/'meow-gui-assets.json'
    descriptor = root/'meow-gui-sdk.toml'
    if manifest.exists() or descriptor.exists():
        raise ValueError('SDK records already exist; qualify a fresh prepared SDK directory')
    fragment = '\nruntime_files = ' + json.dumps(profile['runtime_files']) + '\n[dependencies]\n'
    for name in ('nuklear', 'sdl', 'nuklear_sdl'):
        fragment += name + ' = { path = "vendor/' + name + '" }\n'
    fragment += '\n[environment]\n'
    for key, value in profile['environment'].items():
        fragment += json.dumps(key) + ' = ' + json.dumps(value) + '\n'
    manifest.write_text(json.dumps({'schema': 1, 'host': a.host, 'files': files}, indent=2)+'\n', encoding='utf-8')
    text = ('schema=1\nhost='+json.dumps(a.host)+'\nasset_manifest="meow-gui-assets.json"\n'
            'project_manifest='+json.dumps(fragment)+'\n[[tools]]\nname="assets"\npath="meow-gui-assets.json"\n')
    descriptor.write_text(text, encoding='utf-8')
    print(descriptor)


if __name__ == '__main__':
    main()
