"""Check source-pin freshness and checkout-normalization negative controls."""
from pathlib import Path
import os
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'meow/scripts'))
import meow_pin


def main():
    pin = Path(os.environ.get("MEOW_PIN", ROOT / 'meow/bootstrap/compiler-pin.json'))
    subprocess.run([sys.executable, ROOT / 'meow/scripts/meow_pin.py', '--check-pin',
                    pin], check=True)
    original = meow_pin.ROOT
    try:
        with tempfile.TemporaryDirectory(prefix='meow-pin-controls-') as tmp:
            root = Path(tmp)
            for name in ('compiler', 'runtime', 'stdlib', 'driver', 'scripts'):
                (root / name).mkdir()
            for name in ('build.py', 'compiler_sources.py', 'embed_basic.py'):
                (root / 'scripts' / name).write_bytes(b'# build input\r\n')
            source = root / 'compiler/rule.c'
            source.write_bytes(b'int rule = 1;\r\n')
            meow_pin.ROOT = root
            before = meow_pin.compiler_inputs()
            source.write_bytes(b'int rule = 1;\n')
            assert meow_pin.compiler_inputs() == before, 'Git newline conversion changed source identity'
            source.write_bytes(b'int rule = 2;\n')
            assert meow_pin.compiler_inputs() != before, 'source edit did not invalidate pin'
            source.write_bytes(b'int rule = 1;\n')
            added = root / 'stdlib/new.meo'
            added.write_bytes(b'module added;\n')
            assert meow_pin.compiler_inputs() != before, 'new stdlib source did not invalidate pin'
            added.unlink()
            (root / 'compiler/README.md').write_text('documentation only', encoding='utf-8')
            assert meow_pin.compiler_inputs() == before, 'documentation changed compiler input scope'
    finally:
        meow_pin.ROOT = original
    print('PASS Meow pin freshness and source-change/newline controls')


if __name__ == '__main__':
    main()
