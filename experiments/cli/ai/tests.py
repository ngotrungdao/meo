"""Verify AI stays an optional ordinary CLI experiment outside Meow packages."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))
from meow.applications.prepare26 import create


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    for name in ('dense', 'genann'):
        assert not (ROOT / 'meow/packages' / name).exists()
        assert (ROOT / 'experiments/cli/ai/packages' / name / 'meo.toml').is_file()
    with tempfile.TemporaryDirectory(prefix='meo-ai-cli-') as temporary:
        project = create(Path(temporary), compiler, 'numerical', None, None)
        for command in ([compiler, 'build'], [compiler, 'run', '--', 'weights.csv', '1', '0']):
            result = subprocess.run(command, cwd=project, capture_output=True, timeout=120)
            if result.returncode or b'ALARM' in result.stderr:
                raise RuntimeError((command, result.stdout, result.stderr))
        assert result.stdout.replace(b'\r\n', b'\n') == b'3.25\n', result.stdout
    print('PASS AI packages remain optional and a real CLI experiment builds/runs')


if __name__ == '__main__':
    main()
