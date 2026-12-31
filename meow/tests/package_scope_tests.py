"""Prepare a framework database package and run a real CLI with no AI inputs."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from meow.applications.prepare26 import create


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', type=Path, required=True)
    parser.add_argument('--sqlite', type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    archive = args.sqlite.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix='sqlite-no-ai-') as temporary:
        work = Path(temporary)

        def run(command, cwd=work, ok=True):
            result = subprocess.run(list(map(str, command)), cwd=cwd,
                                    capture_output=True, timeout=300)
            if (result.returncode == 0) != ok or b'ALARM' in result.stderr:
                raise RuntimeError((command, result.returncode, result.stdout, result.stderr))
            return result

        data = work / 'data'
        command = [sys.executable, '-B', ROOT / 'meow/packages/prepare_data.py',
                   '--compiler', compiler, '--sqlite', archive, data]
        run(command)
        assert sorted(path.name for path in data.iterdir()) == ['sqlite']
        library = data / 'sqlite/sdk/sqlite.a'
        before = hashlib.sha256(library.read_bytes()).hexdigest()
        run(command, ok=False)
        assert hashlib.sha256(library.read_bytes()).hexdigest() == before
        project = create(work, compiler, 'notebook', data, None)
        run([compiler, 'build'], project)
        result = run([compiler, 'run', '--', 'probe.db', 'verify'], project)
        assert result.stdout.strip() == b'0', result.stdout
        assert (project / 'probe.db').is_file()
    print('PASS SQLite-only preparation and real notebook CLI build/run without AI dependencies')


if __name__ == '__main__':
    main()
