"""Replace an ordinary default-bound Vo4 method with one compiler binary."""

from pathlib import Path
import argparse
import shutil
import subprocess
import tempfile


def run(compiler, cc, root, answer, explicit=True):
    source, output, executable = (root / name for name in ("main.vo4", "main.c", "main-check"))
    source.write_text(('import std.text as t; ' if explicit else '') + 'exception Wrong {}\n'
                      'void main() { bool v_method = "x".containsPilot("y"); ' +
                      ('bool v_function = t.containsPilot("x", "y"); ' if explicit else '') +
                      f'if (v_method != {answer} || ' +
                      (f'v_function != {answer} || ' if explicit else '') +
                      '!"ab".contains("b")) { throw Wrong(); } }', encoding="utf-8")
    emitted = subprocess.run([compiler, "--emit-c", source, output], capture_output=True, text=True)
    assert emitted.returncode == 0, emitted.stderr
    subprocess.run([cc, "-std=c99", output, "-lm", "-o", executable], check=True,
                   capture_output=True, text=True)
    subprocess.run([executable], check=True, capture_output=True, text=True)
    return output.read_bytes()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    installed = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        compiler = root / installed.name
        shutil.copy2(installed, compiler)
        shutil.copytree(installed.parent / "stdlib", root / "stdlib")
        index = root / "stdlib/default-bindings.toml"
        index.write_text(index.read_text(encoding="utf-8").replace(
            '[native.string]', 'containsPilot = "std.text"\n\n[native.string]'),
                         encoding="utf-8")
        implementation = root / "stdlib/text/src/text/containsPilot.vo4"
        def write(value):
            implementation.write_text(
                'module text;\npublic bool containsPilot(string v_receiver, string v_pattern) '
                f'{{ return {value}; }}\n', encoding="utf-8")
        write("true")
        first = run(compiler, args.cc.resolve(), root, "true")
        run(compiler, args.cc.resolve(), root, "true", explicit=False)
        write("false")
        second = run(compiler, args.cc.resolve(), root, "false")
        run(compiler, args.cc.resolve(), root, "false", explicit=False)
        assert first != second, "replacement did not change generated C"
        write("true")
        third = run(compiler, args.cc.resolve(), root, "true")
        run(compiler, args.cc.resolve(), root, "true", explicit=False)
        assert first == third, "restoration did not restore generated C"
        source, output = root / "main.vo4", root / "main.c"
        stable = output.read_bytes()
        for call in ('"x".containsPilot(true)', '"x".containsPilot()',
                     '"x".containsPilot(v_pattern = "y")',
                     '"x".containsPilot<int64>("y")'):
            source.write_text(f'void main() {{ {call}; }}', encoding="utf-8")
            rejected = subprocess.run([compiler, "--emit-c", source, output],
                                      capture_output=True, text=True)
            assert rejected.returncode != 0 and rejected.stderr, (call, rejected.stderr)
            assert output.read_bytes() == stable, "rejected call changed output"
    print("PASS ordinary method and qualified function replacement/restoration with one compiler")


if __name__ == "__main__":
    main()
