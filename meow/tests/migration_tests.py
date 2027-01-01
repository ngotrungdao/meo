"""Verify product ownership, composed inventories and a real migrated-package consumer."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.catalogue import load_catalogue


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', required=True, type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    assert not (ROOT / 'packages').exists() and not (ROOT / 'applications').exists()
    assert (ROOT / 'stdlib/providers.toml').is_file()
    packages = ROOT / 'meow/packages'
    assert {p.name for p in packages.iterdir() if p.is_dir() and ((p / 'meo.toml').is_file() or (p / 'meo.toml.in').is_file())} == {
        'notes', 'nuklear', 'nuklear_sdl', 'sdl', 'sqlite', 'typography'}
    assert (packages / 'notes/../sqlite/meo.toml').is_file()
    own = load_catalogue(ROOT / 'meow/tests/test_inventory.json', ROOT)
    combined = load_catalogue(ROOT / 'tests/test_inventory.json', ROOT)
    for entry in own:
        assert sum(row['id'] == entry['id'] for row in combined) == 1
    with tempfile.TemporaryDirectory(prefix='meow-migration-') as directory:
        work = Path(directory)

        def run(arguments, cwd=work):
            result = subprocess.run([str(compiler), *map(str, arguments)], cwd=cwd, capture_output=True, timeout=120)
            if result.returncode or b'ALARM' in result.stderr:
                raise RuntimeError((arguments, result.stdout, result.stderr))
            return result.stdout.replace(b'\r\n', b'\n')

        run(['create', 'cli', 'migrated'])
        project = (work / 'migrated').resolve(strict=True)
        manifest = project / 'meo.toml'
        package = ROOT / 'meow/host'
        relative = 'vendor/meowhost' if os.name == 'nt' and project.drive.lower() != package.drive.lower() else os.path.relpath(package, project).replace('\\', '/')
        # Cross-volume Windows projects use an owned local package copy.
        if os.name == 'nt' and project.drive.lower() != package.drive.lower():
            import shutil
            shutil.copytree(package, project / 'vendor/meowhost')
            relative = 'vendor/meowhost'
        with manifest.open('a', encoding='utf8') as output:
            output.write('\n[dependencies]\nmeowhost = {path=' + json.dumps(relative) + '}\n')
        source = project / 'src/migrated/main.meo'
        source.write_text('module migrated; import meowhost; import std.console;\nvoid main(){ console.print(meowhost.current().byteLength() > 0); }\n', encoding='utf8')
        run(['build'], project)
        assert run(['run'], project) == b'true\n'
        # Inventory composition must reject cycles, duplicates and path escapes.
        first, second = work / 'first.json', work / 'second.json'
        for data in [
            {'schema':1, 'entries':[], 'includes':['first.json']},
            {'schema':1, 'entries':[{'id':'same'},{'id':'SAME'}]},
            {'schema':1, 'entries':[], 'includes':['../outside.json']},
        ]:
            first.write_text(json.dumps(data), encoding='utf8')
            try:
                load_catalogue(first, work)
            except ValueError:
                pass
            else:
                raise AssertionError('invalid inventory accepted')
    print('PASS Meow migration ownership, inventory controls and real package build/run')


if __name__ == '__main__':
    main()
