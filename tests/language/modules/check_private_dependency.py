"""Check independent private provider selection and declared helper validation."""

import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile


def emit(compiler, source, generated, body):
    source.write_text("void main() { " + body + " }", encoding="utf-8")
    return subprocess.run([compiler, "--emit-c", source, generated],
                          capture_output=True, text=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    installed = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        compiler = root / installed.name
        shutil.copy2(installed, compiler)
        shutil.copytree(installed.parent / "stdlib", root / "stdlib")
        source, generated = root / "main.meo", root / "main.c"
        result = emit(compiler, source, generated, '"a".toUpper();')
        assert result.returncode == 0, result.stderr
        code = generated.read_text(encoding="utf-8")
        assert "meo_case_upper[]" in code and "meo_word_property[]" not in code
        assert "meo_decomp[]" not in code
        # Supply a private callback from a synthetic dependency. No production
        # Unicode implementation or package name is required by the resolver.
        library = root / "stdlib"
        text = library / "text"
        dep = library / "supportdata"
        (dep / "src/supportdata").mkdir(parents=True)
        (dep / "src/supportdata/api.meo").write_text("module supportdata;")
        owner = text / "meo.toml"
        revision = next(line for line in owner.read_text().splitlines() if line.startswith("stdlib_revision"))
        with owner.open("a") as f:
            f.write('\n[dependencies]\nsupportdata = {path="../supportdata"}\n')
        manifest = dep / "meo.toml"
        manifest.write_text('[package]\nname="supportdata"\nkind="library"\n' + revision +
                            '\n[native]\nsource="support.h"\n[native.select]\n"support.h"=["probe_upper"]\n')
        (dep / "support.h").write_text(
            "static void probe_upper(const struct meo_string_sink *out, MeoTextSpan text) { (void)out; (void)text; }\n")
        case = text / "src/text/case.meo"
        case.write_text(case.read_text().replace("meo_text_to_upper", "probe_upper"))
        result = emit(compiler, source, generated, '"a".toUpper();')
        assert result.returncode == 0, result.stderr
        before = generated.read_bytes()
        assert b"static void probe_upper(" in before and b"meo_case_upper[]" not in before
        original = manifest.read_text(encoding="utf-8")
        manifest.write_text(original.replace('"probe_upper"', '"unused"'), encoding="utf-8")
        result = emit(compiler, source, generated, '"a".toUpper();')
        assert result.returncode != 0 and "missing native helper" in result.stderr
        assert generated.read_bytes() == before
        manifest.write_text(original, encoding="utf-8")
        result = emit(compiler, source, generated, '"a".toUpper();')
        assert result.returncode == 0, result.stderr
        assert generated.read_bytes() == before
        index = root / "stdlib/default-bindings.toml"
        indexed = index.read_text(encoding="utf-8")
        missing = indexed.replace('toUpper = "std.text"\n', "").replace('toUpper = "case"\n', "")
        assert missing != indexed
        index.write_text(missing, encoding="utf-8")
        stable = generated.read_bytes()
        result = emit(compiler, source, generated, '"a".toUpper();')
        assert result.returncode != 0 and "missing installed default declaration" in result.stderr
        assert generated.read_bytes() == stable
        index.write_text(indexed, encoding="utf-8")
        result = emit(compiler, source, generated, '"a".toUpper();')
        assert result.returncode == 0, result.stderr
        result = emit(compiler, source, generated, '" a ".trim();')
        assert result.returncode == 0, result.stderr
        code = generated.read_text(encoding="utf-8")
        assert "meo_case_upper[]" not in code and "meo_word_property[]" not in code
        assert "meo_decomp[]" not in code
        assert "probe_upper" not in code
    print("PASS independent private helper validation, omission and restoration")


if __name__ == "__main__":
    main()
