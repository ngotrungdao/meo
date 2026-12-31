"""Qualify explicitly selected local SDK adapters; never download SDKs or touch existing devices."""
import argparse
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'meow/scripts'))
from meow_pin import record


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', type=Path, required=True)
    parser.add_argument('--sdk', type=Path, required=True)
    parser.add_argument('--adapter', type=Path, required=True)
    parser.add_argument('--simulator-type', help='Create/delete only a new test simulator of this type')
    parser.add_argument('--evidence', type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    host = 'windows-x64' if os.name == 'nt' else 'macos-arm64' if platform.system() == 'Darwin' else 'linux-x64'
    meow = ROOT / 'meow/build' / ('meow.exe' if os.name == 'nt' else 'meow')
    receipt = {'host': host, 'adapter': args.adapter.name, 'operations': []}
    with tempfile.TemporaryDirectory(prefix='meow-sdk-') as directory:
        work = Path(directory)
        home = work / 'home'
        (home / 'bootstrap').mkdir(parents=True)
        shutil.copytree(ROOT / 'meow/catalogue', home / 'catalogue')
        (home / 'bootstrap/compiler-pin.json').write_text(json.dumps({'schema': 1, 'hosts': {host: record(compiler.parent, host)}}), encoding='utf8')
        env = os.environ.copy()
        env.update(MEOW_HOME=str(home), MEOW_CACHE=str(work / 'cache'), MEO_TOOLCHAIN_ROOT=str(compiler.parent))
        env['MEO_CLANG'] = env.get('MEO_CLANG') or shutil.which('clang') or '/usr/bin/clang'

        def run(executable, arguments, cwd=work):
            result = subprocess.run([str(executable), *map(str, arguments)], cwd=cwd, env=env, capture_output=True, timeout=120)
            if result.returncode or b'ALARM' in result.stderr:
                raise RuntimeError((arguments, result.returncode, result.stdout, result.stderr))
            return result.stdout.decode('utf8')

        run(compiler, ['create', 'cli', 'control'])
        assert 'Hello, world!' in run(compiler, ['run'], work / 'control')
        run(compiler, ['build'], ROOT / 'meow')
        run(meow, ['bootstrap', 'install', compiler.parent])
        run(meow, ['sdk', 'register', 'qualified', args.sdk.resolve(strict=True), args.adapter.resolve(strict=True)])
        run(meow, ['sdk', 'verify', 'qualified'])
        devices = json.loads(run(meow, ['devices', '--provider', 'qualified', '--json']))
        assert devices['schema'] == 1 and devices['status'] == 0, devices
        receipt['operations'].append('device-enumeration')
        if args.simulator_type:
            created = json.loads(run(meow, ['emulator', 'create', '--provider', 'qualified', '--device', args.simulator_type, '--app', 'meow-test-' + work.name]))
            device = created['output'].strip()
            try:
                assert len(device) == 36 and all(c in '0123456789ABCDEFabcdef-' for c in device), created
                run(meow, ['emulator', 'start', '--provider', 'qualified', '--device', device])
                run(meow, ['emulator', 'stop', '--provider', 'qualified', '--device', device])
                receipt['operations'].extend(['create-own-simulator', 'boot-own-simulator', 'shutdown-own-simulator'])
            finally:
                # Only the UUID returned by this test's create is ever removed.
                if len(device) == 36:
                    run(meow, ['emulator', 'delete', '--provider', 'qualified', '--device', device])
            receipt['operations'].append('delete-own-simulator')
        run(meow, ['sdk', 'remove', 'qualified'])
        receipt['ok'] = True
        if args.evidence:
            args.evidence.parent.mkdir(parents=True, exist_ok=True)
            args.evidence.write_text(json.dumps(receipt, indent=2) + '\n', encoding='utf8')
        print('PASS local SDK adapter: ' + ', '.join(receipt['operations']))


if __name__ == '__main__':
    main()
