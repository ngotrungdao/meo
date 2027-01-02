"""Check standard distribution and isolation from ordinary dependencies."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import re
import subprocess
import sys
import tempfile
from unittest.mock import patch

ROOT = TESTS.parent
from build import publish_compiler, stage_stdlib
from compiler_sources import sources
from distribution import MANIFEST, verify_install
from embed_basic import HEADER, render


def snapshot(directory):
    return {p.relative_to(directory): p.read_bytes() for p in directory.rglob("*") if p.is_file()}


def check_publish(root):
    output = root / "meo.exe"
    installed = root / "stdlib"
    installed.mkdir()
    marker = installed / "user.txt"
    marker.write_text("keep")
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        built = Path(tmp) / output.name
        built.write_bytes(b"first")
        try:
            publish_compiler(built, output)
        except RuntimeError:
            assert marker.read_text() == "keep" and not output.exists()
        else:
            raise AssertionError("unmanaged library replaced")
    installed.rename(root / "unmanaged")

    for data in (b"first", b"second"):
        with tempfile.TemporaryDirectory(dir=root) as tmp:
            built = Path(tmp) / output.name
            built.write_bytes(data)
            publish_compiler(built, output)
        assert output.read_bytes() == data

    before = snapshot(installed)
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        built = Path(tmp) / output.name
        built.write_bytes(b"third")
        with patch("build.os.replace", side_effect=PermissionError("locked compiler")):
            try:
                publish_compiler(built, output)
            except PermissionError:
                pass
            else:
                raise AssertionError("expected publication failure")
        assert output.read_bytes() == b"second" and snapshot(installed) == before

    broken = root / "broken" / "console"
    broken.mkdir(parents=True)
    (broken.parent / "providers.toml").write_bytes((ROOT / "stdlib/providers.toml").read_bytes())
    (broken / "meo.toml").write_text('[package]\nname = "console"\nkind = "library"\n')
    (broken.parent / "default-bindings.toml").write_bytes((ROOT / "stdlib/default-bindings.toml").read_bytes())
    try:
        stage_stdlib(broken.parent, root / "incomplete")
    except RuntimeError as error:
        assert "Missing standard library module" in str(error), error
    else:
        raise AssertionError("missing source module accepted")


    (broken / "src/console").mkdir(parents=True)
    (broken / "src/console/main.meo").write_text("module console;")
    folder = broken / "native/windows-x86_64"
    folder.mkdir(parents=True)
    for name in ("api.h", "code.a", "code.obj", "code.c"):
        (folder / name).write_bytes(b"fixture")
    staged = root / "adapter"
    stage_stdlib(broken.parent, staged)
    assert {p.name for p in (staged / "console/native/windows-x86_64").iterdir()} == {"api.h", "code.a", "code.c"}


def check_packages(root, compiler):
    # Exercise the current package loader with explicit test dependencies.
    # The ordinary import namespace remains separate from future std lookup.
    names = ("console", "filesystem", "native", "net", "process", "text")
    source = root / "app" / "src" / "app"
    source.mkdir(parents=True)
    packages = root / "stdlib"
    manifest = '[package]\nname = "app"\nkind = "application"\n[dependencies]\n'
    program = "module app;\n"
    for name in names:
        manifest += f'{name} = {{ path = "../stdlib/{name}" }}\n'
        program += f"import {name};\n"
    (root / "app" / "meo.toml").write_text(manifest)
    (source / "main.meo").write_text(program + 'import std.console { print }; void main() { print(42); }\n')
    before = snapshot(packages)
    # Local modules can reuse package names without acquiring compiler bindings.
    for name, body in (("console", "public int64 readLine() { return 40; }"),
                       ("filesystem", "public int64 info() { return 0; }"),
                       ("process", "public int64 argumentCount() { return 2; }")):
        local = root / name
        (local / "src" / name).mkdir(parents=True)
        (local / "meo.toml").write_bytes((packages / name / "meo.toml").read_bytes().split(b"[native]")[0])
        (local / "src" / name / "main.meo").write_text(f"module {name}; {body}")
        manifest = manifest.replace(f"../stdlib/{name}", f"../{name}")
    (root / "app/meo.toml").write_text(manifest.replace("../process", "../stdlib/process"))
    result = subprocess.run([compiler, "build"], cwd=root / "app", capture_output=True, text=True)
    assert result.returncode == 0, result.stderr
    assert subprocess.check_output([Path(result.stdout.strip())], text=True).strip() == "42"
    # Even the former private primitive spelling needs a real body.
    local_api = root / "process/src/process/main.meo"
    saved = local_api.read_bytes()
    local_api.write_bytes(saved + b" int64 _argumentCount();")
    (root / "app/meo.toml").write_text(manifest)
    result = subprocess.run([compiler, "build"], cwd=root / "app", capture_output=True, text=True)
    assert result.returncode == 1 and "expected '{'" in result.stderr, result.stderr
    local_api.write_bytes(saved)
    (root / "app/meo.toml").write_text(manifest)
    (source / "main.meo").write_text(program + "import std.console { print }; void main() { print(console.readLine() + process.argumentCount()); }")
    result = subprocess.run([compiler, "build"], cwd=root / "app", capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(result.stderr)
    exe = Path(result.stdout.strip())
    assert subprocess.check_output([exe], cwd=root, text=True).strip() == "42"
    assert snapshot(packages) == before


def check_standalone(root, compiler):
    app = root / "standalone" / "app"
    app.mkdir(parents=True)
    source = app / "main.meo"
    output = app.parent / "program.c"
    # Unused imports contribute no native source. Both spellings of a live
    # provider must still emit a single adapter, including async reads.
    for imports, body in (
        ("", ""),
        ("import std.console;", ""),
        ("import std.console;", 'console.write("ok");'),
        ("import builtin.console as old; import std.console as io;",
         'old.LineResult line = old.readLineAsync(); io.writeAsync(line.value);'),
    ):
        expected = b"meoConsoleArm(" if "Async" in body else b"meoConsoleWrite("
        source.write_text(f"module app; {imports} void main() {{ {body} }}")
        subprocess.run([compiler, "--emit-c", source, output], cwd=root, check=True)
        code = output.read_bytes()
        for symbol in (b"meoConsoleRead(", b"meoConsoleWrite(", b"meoConsoleArm("):
            definition = b"static int64_t " + symbol
            assert code.count(definition) == int(bool(body) and symbol == expected), (imports, definition)


def check_legacy_host(root, cc, compiler):
    def build(target, inputs, directories):
        if sys.platform == "win32" and cc == (compiler.parent / "llvm/bin/clang.exe").resolve():

            from tests.support.test_support import build_windows_executable
            build_windows_executable(compiler, target, inputs, root, directories)
        else:
            flags = [arg for path in directories for arg in ("-I", path)]
            libraries = ["-lm", "-pthread"] if sys.platform.startswith("linux") else []
            subprocess.run([cc, "-std=c99", *flags, *inputs, *libraries, "-o", target], check=True)

    # A resolver-free C host can still load legacy packages whose own
    # imports use std.*. Both files of the native provider are needed.
    host = root / "host.c"
    host.write_text(r"""
#include "compiler.h"
#include <string.h>
static int app, provider, rejected, loaded;
static const MeoSource entry = {"app/main.meo",
    "module app; import std.console as io; void main() { io.custom(); }"};
static const MeoSource api = {"console/api.meo", "module console; public void custom() {}"};
static const void *resolve(void *context, const void *from, const char *name) {
    return !rejected && from == &app && !strcmp(name, "std.console") ? &provider : NULL;
}
static int load(void *context, const void *owner, const char *name,
                const MeoSource **sources, size_t *count) {
    if (owner == &app && !strcmp(name, "app")) *sources = &entry;
    else if (owner == &provider && !strcmp(name, "console")) {
        ++loaded;
        *sources = &api;
    } else return 0;
    *count = 1;
    return 1;
}
static int validate(void *context, FILE *out, FILE *declarations, FILE *symbols) {
    return !ferror(out) && !ferror(declarations) && !ferror(symbols);
}
static int flags(const char *body, unsigned mask, int expect) {
    MeoSource source = {"app/main.meo", body};
    FILE *out = tmpfile(), *decl = tmpfile(), *symbols = tmpfile();
    int ok = out && decl && symbols;
    if (ok) {
        int compiled = meo_generate_native_project_with_options(&source, 1, out, 1, NULL, NULL,
                                                                decl, symbols, validate, NULL, mask);
        ok = compiled == expect;
        if (ok && compiled) {
            rewind(out);
            char line[256];
            int disabled = 0;
            while (fgets(line, sizeof line, out))
                if (strstr(line, "#define MEO_NO_CHILDREN 1")) disabled = 1;
            ok = disabled == !!(mask & MEO_DISABLE_PROCESS_CHILDREN);
        }
    }
    if (out) fclose(out);
    if (decl) fclose(decl);
    if (symbols) fclose(symbols);
    return ok;
}
int main(void) {
    if (MEO_DISABLE_FILESYSTEM != 4 || MEO_DISABLE_PROCESS != 8 ||
        MEO_DISABLE_FILESYSTEM_CALLABLES != 16 || MEO_DISABLE_PROCESS_CHILDREN != 32) return 6;
    const char *fs = "module app; import std.filesystem { createFile }; "
                     "alias Action = void Function(string); void main() { Action actionValue = createFile; }";
    const char *process = "module app; import builtin.process; void main() { process.argumentCount(); }";
    if (!flags(fs, 4, 0) || !flags(fs, 16, 1) || !flags(process, 8, 0) ||
        !flags(process, 32, 1) || !flags(process, 0, 1)) return 7;
    FILE *scratch = tmpfile();
    if (!scratch) return 2;
    int ok = meo_generate_scoped_project(&entry, 1, scratch, 1, &app, resolve, load, NULL);
    rejected = 1;
    if (!ok || loaded != 1 ||
        meo_generate_scoped_project(&entry, 1, scratch, 1, &app, resolve, load, NULL)) return 3;
    if (!meo_generate("sample.meo", "module sample; import std.text as a; "
                      "import builtin.text as b; void main() { a.count(\"a\", \"a\"); "
                      "b.count(\"b\", \"b\"); \"abc\".count(\"a\"); }", scratch, 1)) return 4;
    if (fclose(scratch)) return 5;
    return !meo_generate("legacy.meo",
        "module legacy; import builtin.console as io; import builtin.native as n; "
        "void main() { own n.Utf8Decoder dOwner = new n.Utf8Decoder(); "
        "own NativeBuffer bOwner = new NativeBuffer(1); bOwner[0] = 65; "
        "weak NativeBuffer bView = bOwner; io.write(dOwner.decode(bView, 0, 1)); dOwner.finish(); }", stdout, 1);
}
""")
    includes = [ROOT / name for name in ("compiler/include", "compiler/src", "compiler/src/core", "driver", "runtime")]
    units = [path for group in ("core", "frontend", "sema", "codegen") for path in sources(group)]
    generator = root / "host.exe"
    build(generator, [host, ROOT / "compiler/src/core/compiler.c", *units], includes)
    output = root / "legacy.c"
    with output.open("wb") as stream:
        result = subprocess.run([generator], stdout=stream, stderr=subprocess.PIPE, text=True)
        assert result.returncode == 0 and "could not resolve standard module" in result.stderr, result
    assert "builtin.filesystem is not supported" in result.stderr and "builtin.process is not supported" in result.stderr
    print("PASS host feature values, disabled imports, callable compatibility and child mask")
    print("PASS scoped provider identity, rejected resolver and resolver-free aliases")
    program = root / "legacy.exe"
    build(program, [output], [root / "stdlib"])
    assert subprocess.check_output([program]) == b"A"
    print("PASS source-only legacy imports with standard provider dependencies")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, help="Also check resolver-free C hosts")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    for source in (ROOT / "stdlib").rglob("*.meo"):
        if re.search(r"\bimport\s+builtin\s*\.", source.read_text(encoding="utf-8")):
            raise AssertionError(f"Use std.* imports in {source}")
    assert HEADER.read_text(encoding="utf-8") == render(), "Run python scripts/embed_basic.py"
    with tempfile.TemporaryDirectory(prefix="meo distribution ") as tmp:
        root = Path(tmp).resolve()
        check_publish(root)
        installed_snapshot = snapshot(root / "stdlib")
        installed_snapshot.pop(Path(MANIFEST))
        reference_snapshot = snapshot(compiler.parent / "stdlib")
        reference_snapshot.pop(Path(MANIFEST))
        assert installed_snapshot == reference_snapshot
        verify_install(root, ROOT)
        if args.cc:
            check_legacy_host(root, args.cc.resolve(), compiler)
        check_standalone(root, compiler)
        check_packages(root, compiler)
    print("PASS standard library distribution, package loading and rollback")


if __name__ == "__main__":
    main()
