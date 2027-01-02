"""Trace actual native input reads in a disposable build against the installed compiler."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import shutil
import subprocess
import sys
import tempfile

from tests.runtime.profiling.profile_packages import ROOT, WINDOWS


def check(root, compiler, cc):
    for part in ("compiler", "scripts", "stdlib", "third_party/tomlc17"):
        shutil.copytree(ROOT / part, root / part, ignore=shutil.ignore_patterns("__pycache__"))
    unit = root / "driver/common/package_native.c"
    code = unit.read_text(encoding="utf8")
    read = "char *part = package_read_file(paths[i], &length);"
    assert code.count(read) == 1
    unit.write_text(code.replace(read, read + r'''
        char *trace = package_path_to_utf8(paths[i]);
        if (trace) fprintf(stderr, "READ %s\n", trace);
        free(trace);'''), encoding="utf8")
    tools = root / "tools"
    tools.mkdir()
    probe = tools / ("meo.exe" if WINDOWS else "meo")
    flags = (["--llvm-root", compiler.parent, "--output-dir", tools] if WINDOWS else
             ["--clang", cc, "--output", probe])
    subprocess.run([sys.executable, root / "scripts/build.py", *flags], check=True)
    assert not (tools / "stdlib/textcase").exists()
    assert not (compiler.parent / "stdlib/textcase").exists()
    normal = Path(shutil.copy2(compiler, tools / ("normal" + probe.suffix)))
    source, out = root / "main.meo", root / "main.c"
    basic = ["output", "unicode_case_data", "unicode_case"]
    locale = basic + ["combining", "locale"]
    words = locale + ["word_data", "words"]
    norm = ["output", "combining", "normalization_data", "normalization"]
    groups = [(basic, ["toUpper()", "toLower()", "toTitle()", 'equalFold("a")']),
              (locale, ['toLowerLocale("tr")', 'toUpperLocale("tr")']),
              (words, ["toTitleWords()", 'toTitleWordsLocale("tr")']),
              (norm, [f"normalize{form}()" for form in ("NFC", "NFD", "NFKC", "NFKD")])]
    cases = [(method, 'void main() { "a".' + method + '; }', files)
             for files, methods in groups for method in methods]
    cases.extend([
        ("search", 'void main() { "abc".contains("b"); }', []),
        ("format", 'void main() { int64 nValue = 9; string s = `${nValue}`; }', []),
        ("console", 'import std.console { print }; void main() { print("a"); }', []),
        ("mixed", 'void main() { "abc".toTitleWords().normalizeNFC(); }', words + norm[2:]),
    ])
    for name, body, expected in cases:
        source.write_text(body)
        subprocess.run([normal, "--emit-c", source, out], check=True)
        baseline = out.read_bytes()
        result = subprocess.run([probe, "--emit-c", source, out], capture_output=True, check=True)
        assert out.read_bytes() == baseline, name
        paths = [Path(line[5:]) for line in result.stderr.decode().splitlines() if line.startswith("READ ")]
        actual = [p.stem for p in paths if p.parent.name == "unicode"]
        assert actual == expected, (name, actual, expected, paths)
        print(name, len(paths), len(actual), len(baseline), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        check(Path(directory), args.compiler.resolve(), args.cc.resolve())
