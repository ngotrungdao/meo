"""Record a Meow bootstrap candidate from an explicitly selected installed Meo.
Does not install, promote, download or delete compiler bundles.
"""
import argparse
import hashlib
import json
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]


def compiler_inputs():
    digest = hashlib.sha256()
    inputs = []
    for name in ('compiler', 'runtime', 'stdlib', 'driver'):
        inputs.extend(p for p in (ROOT/name).rglob('*') if p.is_file() and p.suffix in {'.c', '.h', '.inc', '.meo', '.toml', '.json'})
    inputs.extend(ROOT/'scripts'/name for name in ('build.py', 'compiler_sources.py', 'embed_basic.py'))
    for path in sorted(inputs,key=lambda p:p.relative_to(ROOT).as_posix()):
        digest.update(path.relative_to(ROOT).as_posix().encode() + b'\0')
        # Source identity must survive Git's Windows CRLF checkout conversion.
        # Installed compiler and stdlib identities below still hash exact bytes.
        digest.update(hashlib.sha256(path.read_bytes().replace(b'\r\n',b'\n')).digest())
    return digest.hexdigest()


def record(root, host, toolchain_root=None):
    exe = 'meo.exe' if host.startswith('windows-') else 'meo'
    paths = [root / exe, *sorted((root / 'stdlib').rglob('*'))]
    files = []
    for path in paths:
        if path.is_dir():
            if path.is_symlink():
                raise ValueError('linked seed directory')
            continue
        if not path.is_file() or path.is_symlink():
            raise ValueError('seed input missing or linked: ' + str(path))
        files.append({'path': path.relative_to(root).as_posix(),
                      'sha256': hashlib.sha256(path.read_bytes()).hexdigest()})
    files.sort(key=lambda f: f['path'])
    tool_root = toolchain_root or root
    tools = []
    if host.startswith('windows-'):
        names = ['llvm/bin/clang.exe', 'llvm/bin/ld.lld.exe']
        names += [x.relative_to(tool_root).as_posix() for x in sorted((tool_root / 'llvm/bin').glob('*.dll'))]
        for name in names:
            tools.append({'path': name, 'sha256': hashlib.sha256((tool_root/name).read_bytes()).hexdigest()})
    else:
        import os
        import shutil
        executable = Path(os.environ.get('MEO_CLANG') or shutil.which('clang') or '/usr/bin/clang').resolve(strict=True)
        tools.append({'path': '', 'sha256': hashlib.sha256(executable.read_bytes()).hexdigest()})
    identity = exe + '\n' + ''.join(f["path"] + '\t' + f["sha256"] + '\n' for f in files)
    windows = host.startswith('windows-')
    return {'compiler_inputs': compiler_inputs(), 'id': hashlib.sha256(identity.encode()).hexdigest(), 'executable': exe,
            'cache_env': 'LOCALAPPDATA' if windows else 'XDG_CACHE_HOME',
            'cache_suffix': '/Meow/bootstrap/' + host if windows else '/meow/bootstrap/' + host,
            'fallback_env': 'LOCALAPPDATA' if windows else 'HOME',
            'fallback_suffix': '/Meow/bootstrap/' + host if windows else '/.cache/meow/bootstrap/' + host,
            'files': files, 'toolchain_env': 'MEO_TOOLCHAIN_ROOT' if windows else 'MEO_CLANG',
            'toolchain_files': tools}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler-directory', type=Path)
    parser.add_argument('--host')
    parser.add_argument('--output', type=Path)
    parser.add_argument('--check-pin', type=Path)
    args = parser.parse_args()
    if args.check_pin:
        pin = json.loads(args.check_pin.read_text(encoding='utf-8'))
        expected = compiler_inputs()
        if pin.get('schema') != 1 or not pin.get('hosts') or any(p.get('compiler_inputs') != expected for p in pin['hosts'].values()):
            raise RuntimeError('Meo inputs changed: qualify and refresh Meow compiler pin')
        print('PASS Meow compiler pin input freshness')
        return
    if not args.compiler_directory or not args.host or not args.output:
        parser.error('--compiler-directory, --host and --output are required for a candidate record')
    root = args.compiler_directory.resolve(strict=True)
    data = record(root, args.host)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(data, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
