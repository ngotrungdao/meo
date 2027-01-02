"""Replace an ordinary default-bound Meo method with one compiler binary."""

from pathlib import Path
import argparse
import re
import shutil
import subprocess
import tempfile


def run(compiler, cc, root, answer, explicit="std.text"):
    source, output, executable = root / "main/main.meo", root / "main.c", root / "main-check"
    source.write_text("module main; " + (f'import {explicit} as t; ' if explicit else '') + 'exception Wrong {}\n'
                      'void main() { bool method = "x".containsPilot("y"); ' +
                      ('bool functionValue = t.containsPilot("x", "y"); ' if explicit else '') +
                      f'if (method != {answer} || ' +
                      (f'functionValue != {answer} || ' if explicit else '') +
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
        original = index.read_bytes()
        (root / "main").mkdir()
        source, output = root / "main/main.meo", root / "main.c"
        baseline = 'module main; void main() { "ab".contains("b"); }'
        source.write_text(baseline)
        subprocess.run([compiler, "--emit-c", source, output], check=True)
        before = output.read_bytes()
        index.write_text(index.read_text(encoding="utf-8").replace(
            '[default.string]', '[default.string]\ncontainsPilot = "std.text"'),
                         encoding="utf-8")
        implementation = root / "stdlib/text/src/text/containsPilot.meo"

        def write(value):
            implementation.write_text(
                f'module text;\nbool pilotPrivate() {{ return true; }}\n'
                'public bool containsPilot(string receiverValue, string patternValue) '
                f'{{ return {value}; }}\n', encoding="utf-8")

        write("true")
        first = run(compiler, args.cc.resolve(), root, "true")
        run(compiler, args.cc.resolve(), root, "true", explicit=False)
        run(compiler, args.cc.resolve(), root, "true", explicit="builtin.text")
        write("false")
        second = run(compiler, args.cc.resolve(), root, "false")
        run(compiler, args.cc.resolve(), root, "false", explicit=False)
        run(compiler, args.cc.resolve(), root, "false", explicit="builtin.text")
        assert first != second, "replacement did not change generated C"
        write("true")
        third = run(compiler, args.cc.resolve(), root, "true")
        run(compiler, args.cc.resolve(), root, "true", explicit=False)
        assert first == third, "restoration did not restore generated C"

        def reject(program, message):
            stable = output.read_bytes()
            source.write_text("module main; " + program, encoding="utf-8")
            rejected = subprocess.run([compiler, "--emit-c", source, output], capture_output=True, text=True)
            assert rejected.returncode == 1 and message in rejected.stderr, (program, rejected.stderr)
            assert output.read_bytes() == stable, "rejected input changed output"

        for provider in ("std.text", "builtin.text"):
            reject(f'import {provider} as t; void main() {{ t.pilotPrivate(); }}', "private")
        for call in ('"x".containsPilot(true)', '"x".containsPilot()',
                     '"x".containsPilot(patternValue = "y")',
                     '"x".containsPilot<int64>("y")'):
            reject(f'void main() {{ {call}; }}', "main.meo:1:")
        trial = 'void main() { "x".containsPilot("y"); }'
        write("pilotPrivate()")
        run(compiler, args.cc.resolve(), root, "true", explicit=False)
        write("true")
        metadata = index.read_text(encoding="utf-8")
        index.write_text(metadata.replace('containsPilot = "std.text"', 'containsPilot = "std.textcase"'))
        reject(trial, "cannot load default declaration")
        index.write_text(metadata, encoding="utf-8")
        manifest = root / "stdlib/text/meo.toml"
        saved = manifest.read_bytes()
        stale, count = re.subn(rb"(stdlib_revision\s*=\s*)(\d+)",
                               lambda m: m[1] + str(int(m[2]) - 1).encode(), saved)
        assert count == 1
        manifest.write_bytes(stale)
        reject(trial, "incompatible standard library revision")
        manifest.write_bytes(saved)
        index.write_bytes(original)
        implementation.unlink()
        reject(trial, "containsPilot")
        for provider in ("std.text", "builtin.text"):
            reject(f'import {provider} as t; void main() {{ t.containsPilot("x", "y"); }}', "containsPilot")
        source.write_text(baseline)
        subprocess.run([compiler, "--emit-c", source, output], check=True)
        assert output.read_bytes() == before
    print("PASS installed method addition, replacement, privacy, invalid metadata, removal and restoration")


if __name__ == "__main__":
    main()
