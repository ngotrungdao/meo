"""Record a Meow bootstrap candidate from an explicitly selected installed Meo.
Does not install, promote, download or delete compiler bundles.
"""
import argparse
import hashlib
import json
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]


def compiler_inputs():
    # Compatibility API; the shared fingerprint owner serves all tools.
    import sys
    sys.path.insert(0,str(Path(__file__).resolve().parents[2]/"scripts"))
    from compiler_fingerprint import fingerprint
    return fingerprint(ROOT)


def record(root, host, toolchain_root=None, clang=None):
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
        executable = Path(clang or os.environ.get('MEO_CLANG') or shutil.which('clang') or '/usr/bin/clang').resolve(strict=True)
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
    parser.add_argument('--host', choices=('windows-x64', 'linux-x64', 'macos-arm64'))
    parser.add_argument('--output', type=Path)
    parser.add_argument('--check-pin', type=Path)
    parser.add_argument('--toolchain-root', type=Path)
    parser.add_argument('--clang', type=Path,
                        help='explicit staged Clang wrapper for POSIX release candidates')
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
    base_pin = json.loads((ROOT / 'meow/bootstrap/compiler-pin.json').read_text(encoding='utf-8'))
    fingerprint = compiler_inputs()
    base_pin['qualification'] = ('Host-specific candidate seed generated from the selected compiler and toolchain; '
                                 'release qualification is recorded by the Actions candidate workflow.')
    base_pin['hosts'] = {args.host: record(
        root, args.host,
        args.toolchain_root.resolve(strict=True) if args.toolchain_root else None,
        args.clang.resolve(strict=True) if args.clang else None)}
    base_pin['hosts'][args.host]['compiler_inputs'] = fingerprint
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(base_pin, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
