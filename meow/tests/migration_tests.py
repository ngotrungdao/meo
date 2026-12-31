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
from meow.applications.prepare26 import create


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', required=True, type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    assert not (ROOT / 'packages').exists() and not (ROOT / 'applications').exists()
    assert (ROOT / 'stdlib/providers.toml').is_file()
    packages = ROOT / 'meow/packages'
    assert {p.name for p in packages.iterdir() if p.is_dir() and ((p / 'meo.toml').is_file() or (p / 'meo.toml.in').is_file())} == {
        'dense', 'genann', 'notes', 'nuklear', 'nuklear_sdl', 'sdl', 'sqlite', 'typography'}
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
        project = work / 'migrated'
        manifest = project / 'meo.toml'
        relative = 'vendor/dense' if os.name == 'nt' and project.drive.lower() != packages.drive.lower() else os.path.relpath(packages / 'dense', project).replace('\\', '/')
        # Cross-volume Windows projects use an owned local package copy.
        if os.name == 'nt' and project.drive.lower() != packages.drive.lower():
            import shutil
            shutil.copytree(packages / 'dense', project / 'vendor/dense')
            relative = 'vendor/dense'
        with manifest.open('a', encoding='utf8') as output:
            output.write('\n[dependencies]\ndense = {path=' + json.dumps(relative) + '}\n')
        source = project / 'src/migrated/main.meo'
        source.write_text('module migrated; import dense; import std.console;\nvoid main(){ List<float64> s_weights = new List<float64>();\n' +
                          ''.join('s_weights.add(' + value + ');\n' for value in ['0.0','1.0','0.0','0.0','0.0','1.0','0.0','1.0','1.0']) +
                          'List<float64> w_weights = s_weights; dense.Network s_model = new dense.Network(w_weights);\nconsole.print(s_model.predict(19.0,23.0) == 42.0); }\n', encoding='utf8')
        run(['build'], project)
        assert run(['run'], project) == b'true\n'
        example=create(work, compiler, 'numerical', None, None)
        assert run(['run'], example)==b'3.25\n'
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
