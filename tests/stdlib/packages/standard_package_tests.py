"""Windows package discovery against a private copy of the installed toolchain."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import shutil
import subprocess
import tempfile
import sys

from tests.stdlib.packages.package_build_tests import junction
from tests.support.test_support import build_windows_coff_archive, build_windows_executable


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    installed = args.compiler.resolve()
    with tempfile.TemporaryDirectory(prefix="meo standard packages ") as directory:
        root = Path(directory)
        tools = root / "installed"
        tools.mkdir()
        compiler = Path(shutil.copy2(installed, tools / "meo.exe"))
        library = tools / "stdlib"
        shutil.copytree(installed.parent / "stdlib", library)
        repo = TESTS.parent
        from compiler_sources import sources
        from embed_basic import tomllib
        revision = tomllib.loads((library / "default-bindings.toml").read_text(encoding="utf-8"))["stdlib_revision"]
        units = [path for group in ("core", "frontend", "sema", "codegen") for path in sources(group)]
        probe = tools / "discovery.exe"
        subprocess.run([args.cc.resolve(), "-std=c99", "-I", repo / "compiler/include",
                        "-I", repo / "compiler/src", "-I", repo / "driver",
                        "-I", repo / "third_party/tomlc17", "-I", repo / "runtime", "-o", probe,
                        *units,
                        repo / "tests/stdlib/packages/providers/standard_package_probe.c",
                        repo / "driver/common/package_manifest.c",
                        repo / "third_party/tomlc17/tomlc17.c"], check=True)
        with junction(tools / "llvm", installed.parent / "llvm"), \
             junction(tools / "mingw", installed.parent / "mingw"):
            text_operations(root, compiler, library)
            provider_contracts(root, compiler, library)
            compatibility(root, compiler, library)
            adapters(root, compiler, library, probe, revision)
            check(root, compiler, library, revision)


def text_operations(root, compiler, library):
    """Replace the installed implementation without changing the compiler."""
    app = root / "textops"
    app.mkdir()
    source, target = app / "main.meo", app / "out.c"
    header = library / "text/native/operations.h"
    original = header.read_bytes()
    command = [compiler, "--emit-c", source, target]
    try:
        header.write_bytes(original + b"\n/* replacement text implementation */\n")
        for imports in ("", "import std.text; "):
            source.write_text(imports + 'void main() { " abc ".trim().slice(1, 2); }')
            subprocess.run(command, check=True, cwd=root)
            assert target.read_bytes().count(b"replacement text implementation") == 1
        header.rename(app / "saved.h")
        for expression in ('"1".parseInt64()', '"1".parseFloat64()', '"a".toUpper()'):
            source.write_text("import std.text; void main() { " + expression + "; }")
            subprocess.run(command, check=True, cwd=root)
        source.write_text('void main() { "abc".contains("b"); }')
        failed = subprocess.run(command, capture_output=True, cwd=root)
        assert failed.returncode == 1 and b"cannot load std.text" in failed.stderr
        source.write_text('void main() { "abc".byteLength(); }')
        subprocess.run(command, check=True, cwd=root)
    finally:
        header.write_bytes(original)
    for name, statements in (
        ("utilities", ('"true".parseBool()', '"x".parseChar4()')),
        ("join", ('own List<string> wordsOwner = new List<string>(); wordsOwner.join(",")',)),
        ("integer", ('int32 iValue = "123".parseInt32()', 'string s = (42).toString()',
                     'string s = `${42}`')),
        ("floating", ('float32 f = "1.25".parseFloat32()', 'float64 f = "1".parseFloat64()',
                      'string s = (1.25).toString()', 'string s = `${1.25}`')),
    ):
        adapter = library / "text/native" / (name + ".h")
        saved = adapter.rename(app / adapter.name)
        try:
            for statement in statements:
                source.write_text("void main() { " + statement + "; }")
                failed = subprocess.run(command, capture_output=True, cwd=root)
                assert failed.returncode == 1 and b"cannot load std.text" in failed.stderr, failed.stderr
        finally:
            saved.rename(adapter)
    tables = library / "text/native/unicode/unicode_case_data.h"
    saved = tables.rename(app / tables.name)
    try:
        source.write_text('void main() { " abc ".trim(); }')
        subprocess.run(command, check=True, cwd=root)
        source.write_text('void main() { "abc".equalFold("ABC"); }')
        failed = subprocess.run(command, capture_output=True, cwd=root)
        assert failed.returncode == 1 and b"cannot load std.text" in failed.stderr, failed.stderr
    finally:
        saved.rename(tables)
    print("PASS installed text replacement, missing provider and core-only strings")


def provider_contracts(root, compiler, library):
    app = root / "contracts/app"
    app.mkdir(parents=True)
    source = app / "main.meo"
    source.write_text("module app; import std.console as io; import builtin.console as old; "
                      "import std.filesystem as fs; import builtin.filesystem as files; "
                      "import std.process as cli; import builtin.process as legacy; "
                      'void main() { try { io.write("ok"); } catch (old.ConsoleError errorValue) {} catch (cli.ProcessError processValue) {} }')
    target = root / "contracts.c"

    def compile_api(error=None):
        result = subprocess.run([compiler, "--emit-c", source, target], cwd=root,
                                capture_output=True, text=True, timeout=60)
        if error:
            assert result.returncode == 1 and error in result.stderr, result.stderr
        else:
            assert result.returncode == 0, result.stderr

    compile_api()
    original = target.read_bytes()
    # Child errors are ordinary Meo exceptions. There is no compiler layout contract.
    process_api = library / "process/src/process/api.meo"
    saved = process_api.read_bytes()
    try:
        process_api.write_bytes(saved.replace(b"public exception", b"exception"))
        compile_api("private")
        assert target.read_bytes() == original
    finally:
        process_api.write_bytes(saved)

    filesystem = library / "filesystem/src/filesystem/api.meo"
    original_api = filesystem.read_bytes()
    try:
        filesystem.write_bytes(original_api.replace(b"statusValue, capacityValue);", b"statusValue, capacityValue); statusValue = statusValue + 10;")
                               .replace(b"statusValue, lengthValue);", b"statusValue, lengthValue); statusValue = statusValue + 20;")
                               .replace(b'meoFsTruncate(state, nValue, lengthValue);',
                                        b'meoFsTruncate(state, nValue, lengthValue + 1);'))
        source.write_text('module app; import std.filesystem as fs; import builtin.filesystem as old; '
                          'import std.console { print }; void main() { own NativeBuffer bOwner = new NativeBuffer(1); '
                          'fs.writeText("data", "a"); print(old.readAt("data", bOwner, 0)); '
                          'print(fs.writeAt("data", bOwner, 1, 0)); '
                          'fs.createFile("created"); old.truncateFile("created", 4); '
                          'print(fs.size("created")); }')
        subprocess.run([compiler, source], cwd=root, check=True, timeout=90)
        assert subprocess.check_output([app / "main.exe"], cwd=root, text=True).splitlines() == ["11", "21", "5"]
    finally:
        filesystem.write_bytes(original_api)

    # Both import spellings must execute the installed Meo bodies.
    console = library / "console/src/console/api.meo"
    process = library / "process/src/process/api.meo"
    writer, arguments = console.read_bytes(), process.read_bytes()
    try:
        # Exercise private references inside the provider as well as public calls.
        console.write_bytes(writer.replace(
            b'_send(textValue2, 0, "write");',
            b'WriteStream sendValue = _send; sendValue(textValue2, 1, "writeError");'
        ) + b"\nalias WriteStream = void Function(string, int64, string);\n")
        process.write_bytes(arguments.replace(
            b"return _argumentCount();",
            b"CountArgs countValue = _argumentCount; return 13 + (countValue() ?? -1);"
        ) + b"\nalias CountArgs = int64 Function();\n")
        source.write_text('module app; import std.console as io; import builtin.console as old; '
                          'import std.process as cli; import builtin.process as legacy; '
                          'void main() { io.write("a"); old.write("b"); '
                          'cli.setExitCode(cli.argumentCount() + legacy.argumentCount()); }')
        subprocess.run([compiler, source], cwd=root, check=True, timeout=90)
        result = subprocess.run([app / "main.exe"], capture_output=True, timeout=30)
        assert (result.returncode, result.stdout, result.stderr) == (26, b"", b"ab"), result
    finally:
        console.write_bytes(writer)
        process.write_bytes(arguments)
    compile_api()
    print("PASS console, process and filesystem provider contracts and output preservation")


def compatibility(root, compiler, library):
    app = root / "compatibility/app"
    app.mkdir(parents=True)
    source = app / "main.meo"
    modules = ("console", "process", "filesystem", "net", "native", "text")
    entries = [library / name / "src" / name / (name + ".meo") for name in modules]
    saved = [entry.read_bytes() for entry in entries]
    try:
        for i, entry in enumerate(entries, 1):
            with entry.open("a") as stream:
                stream.write(f"\npublic int64 providerValue() {{ return {i}; }}\n")
        for prefix in ("builtin", "std"):
            imports = "".join(f"import {prefix}.{name} as api{i}; " for i, name in enumerate(modules))
            values = " + ".join(f"api{i}.providerValue()" for i in range(len(modules)))
            source.write_text(f"module app; import std.console {{ print }}; {imports}void main() {{ print({values}); }}")
            subprocess.run([compiler, source], cwd=root, timeout=90, check=True)
            assert subprocess.check_output([app / "main.exe"], text=True).strip() == str(sum(range(1, len(modules) + 1)))
            generated = (app / "main.c").read_bytes()
            if prefix == "builtin":
                legacy = generated
            else:
                assert generated == legacy
    finally:
        for entry, content in zip(entries, saved):
            entry.write_bytes(content)
    print("PASS all catalog imports use installed declarations and emit identical C")


def shared_dependencies(root, compiler, library, archive):
    work = root / "shared providers"
    console = library / "console/src/console/console.meo"
    saved = console.read_bytes()

    def package(name, body, deps=(), kind="library"):
        folder = work / name
        module = folder / "src" / name
        module.mkdir(parents=True)
        manifest = f'[package]\nname="{name}"\nkind="{kind}"\n'
        if deps:
            manifest += "[dependencies]\n" + "".join(
                f'{dep} = {{ path = "../{dep}" }}\n' for dep in deps)
        (folder / "meo.toml").write_text(manifest)
        (module / "main.meo").write_text(f"module {name}; " + body)
        return folder

    def run(folder, *args, error=None):
        result = subprocess.run([compiler, *args], cwd=folder, capture_output=True, text=True, timeout=120)
        if error:
            assert result.returncode == 1 and error in result.stderr, result.stderr
        else:
            assert result.returncode == 0, result.stderr
            return Path(result.stdout.strip())

    console.write_text("module console; import std.process as p; "
                       "public int64 indirect() { return p.answer(); }")
    package("first", "import std.console; public int64 value() { return console.indirect(); }")
    package("second", "import builtin.process { answer }; public int64 value() { return answer(); }")
    imports = "import first; import second; "
    deps = ("first", "second")
    app = package("demo", imports + "import std.console { print }; void main() { print(first.value() + second.value()); }",
                  deps, "application")
    lib = package("bridge", imports + 'export "C" int64 total() { return first.value() + second.value(); }', deps)
    locks = {}
    for folder in (app, lib):
        run(folder, "update")
        locks[folder] = (folder / "meo.lock").read_bytes()
        assert all(word not in locks[folder] for word in (b"console", b"process", b"stdlib"))
    exe = run(app, "build", "--locked")
    assert subprocess.check_output([exe], text=True).strip() == "84"
    bundle = run(lib, "build", "--locked")
    dll = bundle / "bridge.dll"
    header = bundle / "bridge.h"
    consumer = work / "consumer.c"
    consumer.write_text("""#include "bridge.h"
int main(void) {
    meo_context *context = 0;
    int64_t value = 0;
    if (meo_p6_bridge_context_create(&context)) return 1;
    int failed = meo_p6_bridge_total(context, &value) || value != 84;
    return meo_p6_bridge_context_destroy(context) || failed;
}
""")
    client = work / "client.exe"
    build_windows_executable(compiler, client, [consumer, dll], work, include_dirs=[bundle])
    shutil.copy2(dll, work / dll.name)
    subprocess.run([client], cwd=work, check=True, timeout=30)
    before = {path: path.read_bytes() for path in (exe, dll, header)}
    hidden = archive.rename(archive.with_suffix(".absent"))
    try:
        for folder in (app, lib):
            run(folder, "build", "--locked", error="native.libraries path")
    finally:
        hidden.rename(archive)
        console.write_bytes(saved)
    source = app / "src/demo/main.meo"
    source.write_text("module demo; import first; import process; void main() {}")
    run(app, "build", "--locked", error="could not resolve module 'process'")
    assert all(path.read_bytes() == data for path, data in before.items())
    assert all((folder / "meo.lock").read_bytes() == data for folder, data in locks.items())
    print("PASS locked shared providers, transitive imports, C consumer and failure preservation")


def adapters(root, compiler, library, probe, revision):
    provider = library / "process"
    manifest = provider / "meo.toml"
    entry = provider / "src/process/process.meo"
    api = provider / "src/process/api.meo"
    original = manifest.read_bytes(), entry.read_bytes(), api.read_bytes()
    # Exercise the mixed-provider path under the compiler allocation ledger.
    # Keep the adapter small so a complete failure sweep stays practical.
    api.write_text(api.read_text().split('extern "C"', 1)[0])
    (provider / "native/mixed.h").write_text(
        "// meo:auto\nstatic int unused(void) { return 0; }\n#error unused\n// meo:end\n"
        "// meo:auto\nstatic int64_t meo_adapter_extra(void) { return 1; }\n// meo:end\n")
    manifest.write_text(manifest.read_text().split("[native]", 1)[0] +
                        '[native]\nsource="native/mixed.h"\nlinked_symbols=["meo_adapter_answer"]\n')
    folder = provider / "native/windows-x86_64"
    folder.mkdir(parents=True)
    header = folder / "answer.h"
    header.write_text("#include <stdint.h>\nint64_t meo_adapter_answer(void);\n")
    code = folder / "answer.c"
    code.write_text('#include "answer.h"\nint64_t meo_adapter_answer(void) { return 42; }')
    archive = folder / "answer.a"
    build_windows_coff_archive(compiler, code, archive, root)
    with manifest.open("a") as stream:
        stream.write('\nheaders=["native/{target}/answer.h"]\n'
                     'libraries=["native/{target}/answer.a"]\n[native.select]\n'
                     '"native/{target}/answer.h"=["meo_adapter_answer"]\n'
                     '"native/{target}/answer.a"=["meo_adapter_answer"]\n')
    entry.write_text('module process; extern "C" int64 meo_adapter_answer(); '
                     'extern "C" int64 meo_adapter_extra(); '
                     'public int64 answer() { unsafe { return meo_adapter_answer() + meo_adapter_extra() - 1; } }')
    print("START compiler and package allocation sweep")
    result = subprocess.run([probe], cwd=compiler.parent, capture_output=True, text=True, timeout=180)
    if result.returncode:
        raise RuntimeError(result.stdout + result.stderr[-600:])
    print(result.stdout.strip())
    # The remaining call is inline. The dead declaration must not require
    # its package archive, even while the inline adapter is live.
    unused = root / "unusedlinked"
    unused.mkdir()
    unused_source = unused / "main.meo"
    unused_source.write_text("module unusedlinked; import std.process as p; "
                             "import std.console { print }; void main() { print(p.answer()); }")
    active = entry.read_text()
    entry.write_text(active.replace("meo_adapter_answer() + meo_adapter_extra() - 1", "meo_adapter_extra()"))
    hidden_archive = archive.rename(archive.with_suffix(".absent"))
    try:
        subprocess.run([compiler, unused_source], cwd=root, check=True, timeout=90)
        assert subprocess.check_output([unused / "main.exe"], text=True).strip() == "1"
    finally:
        hidden_archive.rename(archive)
        entry.write_text(active)
    print("PASS mixed provider with no linked calls")
    compatible = manifest.read_text()
    manifest.write_text(compatible.replace(f"stdlib_revision = {revision}", "stdlib_revision = 3"))
    print("START revision mismatch allocation sweep")
    mismatch = subprocess.run([probe, "mismatch"], cwd=compiler.parent, capture_output=True, text=True, timeout=180)
    assert mismatch.returncode == 0 and "incompatible standard library revision" in mismatch.stderr
    print(mismatch.stdout.strip())
    manifest.write_text(compatible)
    shared_dependencies(root, compiler, library, archive)
    work = root / "adapter"
    app = work / "src/app"
    app.mkdir(parents=True)
    source = app / "main.meo"
    source.write_text("module app; import std.console { print }; import builtin.process as p; import builtin.process { answer }; "
                      "void main() { print(answer() + p.answer()); }")
    output = work / "result.c"
    print("START mixed-provider adapter C emission")
    subprocess.run([compiler, "--emit-c", source, output], cwd=root, check=True, timeout=90)
    print("START mixed-provider adapter executable build")
    subprocess.run([compiler, source], cwd=root, check=True, timeout=90)
    print("START mixed-provider adapter execution")
    assert subprocess.check_output([app / "main.exe"], text=True, timeout=30).strip() == "84"
    # Explicit consumer inputs coexist with provider-owned inputs.
    consumer = source.read_text()
    (work / "local.h").write_text("#include <stdint.h>\nint64_t local_answer(void);\n")
    (work / "local.c").write_text('#include "local.h"\nint64_t local_answer(void) { return 1; }')
    build_windows_coff_archive(compiler, work / "local.c", work / "local.a", root)
    source.write_text('module app; import std.console { print }; import std.process as p; extern "C" int64 local_answer(); '
                      'void main() { unsafe { print(p.answer() + local_answer()); } }')
    subprocess.run([compiler, "--c-header", work / "local.h", "--native-lib", work / "local.a",
                    source], cwd=root, check=True, timeout=90)
    assert subprocess.check_output([app / "main.exe"], text=True).strip() == "43"
    source.write_text(consumer)
    lib = root / "adapterlib"
    (lib / "src/adapterlib").mkdir(parents=True)
    (lib / "meo.toml").write_text('[package]\nname="adapterlib"\nkind="library"\n')
    (lib / "src/adapterlib/api.meo").write_text(
        'module adapterlib; import builtin.process as p; export "C" int64 answer() { return p.answer(); }')
    result = subprocess.run([compiler, "build"], cwd=lib, capture_output=True, text=True, timeout=90)
    assert result.returncode == 0 and list(lib.rglob("adapterlib.dll")), result.stderr
    (work / "meo.toml").write_text('[package]\nname="app"\nkind="application"\n')
    result = subprocess.run([compiler, "build"], cwd=work, capture_output=True, text=True, timeout=90)
    assert result.returncode == 0, result.stderr
    exe = Path(result.stdout.strip())
    assert subprocess.check_output([exe], text=True).strip() == "84"
    previous = output.read_bytes(), exe.read_bytes()
    archive.rename(folder / "missing.a")
    for cmd, cwd in [(["--emit-c", source, output], root), (["build"], work)]:
        result = subprocess.run([compiler, *cmd], cwd=cwd, capture_output=True, text=True, timeout=90)
        assert result.returncode == 1 and "native.libraries path" in result.stderr, result.stderr
    assert previous == (output.read_bytes(), exe.read_bytes())
    source.write_text('module app; import std.console; void main() { console.write("ok"); }')
    subprocess.run([compiler, "--emit-c", source, output], cwd=root, check=True, timeout=90)
    manifest.write_bytes(original[0])
    entry.write_bytes(original[1])
    api.write_bytes(original[2])
    print("PASS native standard adapter, standalone, package, reachability and failed output preservation")


def standalone(root, compiler, error=None):
    work = root / "standalone"
    app = work / "app"
    source = app / "main.meo"
    output = work / "main.c"
    if error:
        before = output.read_bytes()
        result = subprocess.run([compiler, "--emit-c", source, output], cwd=root,
                                capture_output=True, text=True, timeout=60)
        assert result.returncode == 1 and error in result.stderr, result.stderr
        assert output.read_bytes() == before
        return
    app.mkdir(parents=True)
    for name in ("console", "helpers"):
        (work / name).mkdir()
        (work / name / "local.meo").write_text(
            f"module {name}; public int64 value() {{ return 3; }}")
    source.write_text("""module app; import std.console { print };
import console;
import std.console as io;
import std.console { number };
import builtin.console as old;
import std.process;
import std.filesystem;
import std.net;
import std.native;
void main() {
    io.write("value=");
    print(number() + console.value());
    print(old.number() == io.number());
}
""")
    subprocess.run([compiler, "--emit-c", source, output], cwd=root, check=True, timeout=60)
    assert output.stat().st_size
    subprocess.run([compiler, source], cwd=root, check=True, timeout=120)
    exe, = work.rglob("main.exe")
    assert subprocess.check_output([exe], cwd=root, text=True).splitlines() == ["value=42", "true"]
    assert not any(work.rglob("meo.toml")) and not any(work.rglob("meo.lock"))
    print("PASS standalone standard imports, local modules, C emission and executable")


def dependency_identity(root, compiler, library):
    process = library / "process"
    manifest = process / "meo.toml"
    entry = process / "src/process/process.meo"
    original = manifest.read_bytes(), entry.read_bytes()
    app = root / "dependency" / "app"
    app.mkdir(parents=True)
    source = app / "main.meo"
    source.write_text("module app; import std.console { print }; import std.process; void main() { print(process.answer()); }")
    with manifest.open("a") as stream:
        stream.write("\n[dependencies]\nconsole = { path = '../console' }\n")
    dependency = library / "console/meo.toml"
    saved = dependency.read_bytes()
    try:
        dependency.write_text('[package]\nname="console"\nkind="library"\nstdlib_revision=999\n')
        result = subprocess.run([compiler, "--emit-c", source, root / "unexpected.c"],
                                cwd=root, capture_output=True, text=True, timeout=60)
        assert result.returncode == 1 and "incompatible standard library revision 999" in result.stderr
        assert not (root / "unexpected.c").exists()
    finally:
        dependency.write_bytes(saved)
    imports = ["import console as dep;", "import std.console as io;"]
    try:
        for order in (imports, reversed(imports)):
            entry.write_text("module process; " + " ".join(order) +
                             " public int64 answer() { return dep.number() + io.number(); }")
            subprocess.run([compiler, source], cwd=root, check=True, timeout=120)
            exe, = app.parent.rglob("main.exe")
            assert subprocess.check_output([exe], cwd=root, text=True).strip() == "78"
    finally:
        manifest.write_bytes(original[0])
        entry.write_bytes(original[1])
    print("PASS standard dependency identity in both import orders")


def check(root, compiler, library, revision):
    app = root / "project"
    src = app / "src"
    for name in ("app", "std", "console"):
        (src / name).mkdir(parents=True)
    (app / "meo.toml").write_text('[package]\nname = "app"\nkind = "application"\n')
    (src / "std/local.meo").write_text("module std; public int64 number() { return 1; }")
    (src / "console/local.meo").write_text("module console; public int64 number() { return 2; }")
    source = src / "app/main.meo"

    def build(*args, error=None):
        result = subprocess.run([compiler, "build", *args], cwd=app, capture_output=True,
                                text=True, encoding="utf-8", timeout=120)
        if error:
            if result.returncode != 1 or error not in result.stderr or exe.read_bytes() != original:
                raise RuntimeError(f"expected {error}: {result.stderr}")
        elif result.returncode:
            raise RuntimeError(result.stderr)
        else:
            return Path(result.stdout.strip())

    console = library / "console"
    provider = console / "src/console/console.meo"
    helper = console / "src/helpers"
    helper.mkdir()
    (helper / "answer.meo").write_text("module helpers; public int64 value() { return 39; }")
    provider.write_text("module console; import helpers; int64 hidden() { return helpers.value(); } "
                        "public int64 number() { return hidden(); }")
    manifest = console / "meo.toml"
    manifest.write_text(manifest.read_text().replace('[package]', '[package]\nversion = "999.0.0"'))
    standalone(root, compiler)
    dependency_identity(root, compiler, library)
    sibling = src / "app/reader.meo"
    sibling.write_text("""module app;
import builtin.filesystem as old;
void readMissing() { string textValue2 = old.readText("missing-835.txt"); }
""")
    source.write_text("""module app; import std.console { print };
import std;
import console;
import std.console as terminal;
import std.console { number };
import builtin.console as old;
import std.process as cli;
import std.net;
import std.filesystem;
import std.native;
void main() {
    terminal.write("value=");
    print(std.number() + console.number() + number());
    print(cli.argumentCount() >= 0);
    print(terminal.number() == old.number());
    try { readMissing(); } catch (filesystem.FileError errorValue) { print("caught"); }
}
""")
    exe = build()
    assert subprocess.check_output([exe], cwd=root, text=True).splitlines() == ["value=42", "true", "true", "caught"]
    lock = app / "meo.lock"
    subprocess.run([compiler, "update"], cwd=app, check=True, capture_output=True, timeout=60)
    before = lock.read_bytes()
    assert b"stdlib" not in before
    build("--locked")
    assert lock.read_bytes() == before

    # A later import using the other spelling must reuse the same provider.
    late = src / "late"
    late.mkdir()
    (late / "late.meo").write_text("module late; import std.console as io; "
                                   "public int64 answer() { return io.number(); }")
    source.write_text("module app; import std.console { print }; import late; import builtin.console as old; "
                      "void main() { print(late.answer()); }")
    exe = build()
    assert subprocess.check_output([exe], cwd=root, text=True).strip() == "39"
    original = exe.read_bytes()
    for imports, body, error in [
        ("import std.filesystem { meoFsDirOpen };", "", "private to module 'filesystem'"),
        ("import std.filesystem { meoFsWorker };", "", "private to module 'filesystem'"),
        ("import std.filesystem { meoFsOpenText };", "", "private to module 'filesystem'"),
        ("import std.filesystem { meoFsSaveText };", "", "private to module 'filesystem'"),
        ("import std.filesystem { meoFsWriteText };", "", "private to module 'filesystem'"),
        ("import std.filesystem { meoFsCreate };", "", "private to module 'filesystem'"),
        ("import builtin.filesystem { meoFsTruncate };", "", "private to module 'filesystem'"),
        ("import std.filesystem { meoFsInfo };", "", "private to module 'filesystem'"),
        ("import std.filesystem { meoFsRead };", "", "private to module 'filesystem'"),
        ("import builtin.filesystem { meoFsWrite };", "", "private to module 'filesystem'"),
        ("import std.process as cli;", "cli._argumentCount();", "private to module 'process'"),
        ("import builtin.process { _argumentAt };", "", "private to module 'process'"),
        ("import std.process { _setExitCode };", "", "private to module 'process'"),
        ("import std.console as io;", "io.meoConsoleRead();", "private to module 'console'"),
        ("import builtin.console { meoConsoleWrite };", "", "private to module 'console'"),
        ("import std.console as io;", "io.hidden();", "private to module 'console'"),
        ("import std.console { hidden };", "", "private to module 'console'"),
        ("import std.console { value };", "", "has no declaration 'value'"),
        ("import std.console; import builtin.console;", "", "duplicate import binding 'console'"),
        ("import std.console { number }; import builtin.console as number;", "",
         "duplicate import binding 'number'"),
        ("import std.console as io; import std.process as cli;", "io.cli.argumentCount();",
         "expected a managed object reference"),
        ("import std.console as io;", 'string dataValue = old.readText("file");', "expected a managed object reference"),
    ]:
        source.write_text(f"module app; {imports} void main() {{ {body} }}")
        build(error=error)
    print("PASS shared exception identity, private access, file scope and binding conflicts")
    source.write_text("module app; import std.console; import helpers; void main() {}")
    build(error="could not resolve module 'helpers'")
    source.write_text("module app; import std.Console; void main() {}")
    build(error="unknown standard module 'std.Console'")
    source.write_text("module app; import std.console; void main() {}")
    provider.write_text("module console; import app;")
    build("--locked", error="could not resolve module 'app'")
    provider.write_text("module console; import std.console as again;")
    build(error="cannot import itself")
    provider.write_text("module console; import builtin.console as again;")
    build(error="cannot import itself")
    provider.write_text("module console; import helpers;")
    (helper / "answer.meo").write_text("module helpers; import builtin.console as again;")
    build(error="circular import")
    provider.write_text("module other;")
    build(error="expected module 'console'")
    provider.write_text("module console;")
    manifest = console / "meo.toml"
    base = '[package]\nname="console"\nkind="library"\n'
    for field, error in [
        ("", "missing package.stdlib_revision"),
        (f"stdlib_revision={revision - 1}",
         f"incompatible standard library revision {revision - 1}, compiler requires revision {revision}"),
        ("stdlib_revision=0", "positive integer"),
        ('stdlib_revision="1"', "positive integer"),
    ]:
        manifest.write_text(base + field + "\n")
        build("--locked", error=error)
        standalone(root, compiler, error)
        assert lock.read_bytes() == before
    source.write_text("module app; import builtin.console; void main() {}")
    build("--locked", error="positive integer")
    source.write_text("module app; import builtin.process; void main() {}")
    build("--locked")
    original = exe.read_bytes()
    source.write_text("module app; import std.console; void main() {}")
    print("PASS standard revision checks, metadata independence, lazy discovery and locked output")
    valid = base + f"stdlib_revision={revision}\n"
    manifest.write_text(valid + '[dependencies]\napp={path="../../../project"}\n')
    build("--locked", error="standard package escapes the installed standard library")
    manifest.write_text(valid + '[dependencies]\nprocess={path="../process"}\n')
    process_manifest = library / "process/meo.toml"
    previous = process_manifest.read_bytes()
    try:
        with process_manifest.open("a") as stream:
            stream.write('[dependencies]\nconsole={path="../console"}\n')
        build("--locked", error="dependency cycle")
    finally:
        process_manifest.write_bytes(previous)
    assert lock.read_bytes() == before
    print("PASS standard provider isolation, dependency cycles and lock preservation")
    manifest.write_text(valid.replace('name="console"', 'name="other"'))
    build(error="expected standard package and entry module")
    manifest.write_text(base.replace('kind="library"', 'kind="application"'))
    build(error="standard packages must be source libraries")
    for path in ("native/absent.h", "../process/meo.toml"):
        manifest.write_text(valid + f'[native]\nsource="{path}"\n')
        build(error="cannot read native.source")
        standalone(root, compiler, "cannot read native.source")
    manifest.write_text(valid + '[native]\nheaders=["a.h"]\n')
    build()  # An unused provider needs no header.
    original = exe.read_bytes()
    provider.write_text('module console; extern "C" int64 testHeader(); '
                        'public int64 live() { unsafe { return testHeader(); } }')
    source.write_text("module app; import std.console; void main() { console.live(); }")
    build(error="native.headers path")
    manifest.write_text("invalid")
    build(error="invalid TOML")
    standalone(root, compiler, "invalid TOML")
    console.rename(library / "absent")
    source.write_text("module app; import builtin.console; void main() {}")
    standalone(root, compiler, "could not resolve standard module")
    build(error="could not resolve standard module 'std.console'")
    source.write_text("module app; import std.process; void main() { int64 countValue = process.argumentCount(); }")
    build()
    print("PASS installed package discovery, aliases, local names, lockfile and failed builds")


if __name__ == "__main__":
    # Keep the supervisor out of the job. Invoke main only after assignment,
    # including when this fixture is started by tests/infrastructure/run.py.
    from tests.support.windows_test_guard import run_suite
    sys.exit(run_suite([sys.executable, "-I", "-B", "-u", "-c",
                  "import sys; sys.path.insert(0, sys.argv.pop(1)); "
                  "from standard_package_tests import main; main()",
                  str(TESTS), *sys.argv[1:]]))
