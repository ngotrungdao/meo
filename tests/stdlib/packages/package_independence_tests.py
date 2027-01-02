#!/usr/bin/env python3
"""Exercise standard imports, transitive native inputs and ordinary replacements."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import hashlib
from contextlib import ExitStack, contextmanager
import os
import platform
import re
import shutil
import subprocess
import sys
import tempfile

from tests.support.test_support import build_windows_coff_archive, build_windows_executable, find_archiver, sweep_utf8_allocations

WINDOWS = os.name == "nt"
MAC = sys.platform == "darwin"


def run(cwd, *args, error=None, expected=None):
    result = subprocess.run(args, cwd=cwd, capture_output=True, text=True, timeout=120)
    if error is not None:
        if result.returncode != 1 or error not in result.stderr:
            raise AssertionError(f"Expected {error!r}: {result}")
    elif result.returncode or (expected is not None and (result.stdout.strip() != expected or result.stderr)):
        raise AssertionError(result)
    return result.stdout.strip()


@contextmanager
def patch_file(path, text):
    saved = path.read_bytes()
    try:
        path.write_text(text, encoding="utf-8")
        yield
    finally:
        path.write_bytes(saved)


def package(root, name, body, dependencies=(), kind="library"):
    folder = root / name
    entry = folder / "src" / name / "main.meo"
    entry.parent.mkdir(parents=True)
    entry.write_text(f"module {name}; {body}\n", encoding="utf-8")
    manifest = f'[package]\nname="{name}"\nkind="{kind}"\n'
    if dependencies:
        manifest += "[dependencies]\n" + "".join(
            f'{dep}={{path="../{dep}"}}\n' for dep in dependencies)
    (folder / "meo.toml").write_text(manifest, encoding="utf-8")
    return folder


def copy_provider(provider, destination, manifest_tail):
    """Rename a package's entry module while keeping its imports and native inputs."""
    shutil.copytree(provider, destination)
    module = destination / "src" / destination.name
    (destination / "src" / provider.name).rename(module)
    for path in module.glob("*.meo"):
        text = path.read_text(encoding="utf-8")
        path.write_text(text.replace(f"module {provider.name};", f"module {destination.name};", 1),
                        encoding="utf-8")
    (destination / "meo.toml").write_text(
        f'[package]\nname="{destination.name}"\nkind="library"\n' + manifest_tail, encoding="utf-8")


def check_split_provider(root, compiler, cc):
    root.mkdir()
    provider = package(root, "split", """
        extern "C" int64 split_answer();
        public int64 answer() { unsafe { return split_answer(); } }
    """)
    app = package(root, "usesplit", """
        import split as s;
        import std.console as io;
        void main() { io.print(s.answer()); }
    """, ["split"], "application")
    os_name = "windows" if WINDOWS else "macos" if MAC else "linux"
    arch = "arm64" if MAC or (not WINDOWS and platform.machine() in ("aarch64", "arm64")) else "x86_64"
    (provider / "shared.h").write_text("#define BASE 40 // no final newline")
    (provider / os_name).mkdir()
    (provider / os_name / "host.h").write_text("#define OFFSET 2")
    target = provider / (os_name + "-" + arch)
    target.mkdir()
    leaf = target / "answer.h"
    leaf.write_text("static int64_t split_answer(void) { return BASE + OFFSET; }")
    manifest = provider / "meo.toml"
    base = manifest.read_text() + "[native]\n"
    valid = 'sources=["shared.h","{os}/host.h","{target}/answer.h"]\n'
    manifest.write_text(base + valid)
    run(app, compiler, "update")
    exe = run(app, compiler, "build")
    run(app, exe, expected="42")
    leaf.write_text("static int64_t split_answer(void) { return 43; }")
    run(app, compiler, "build", "--locked")
    run(app, exe, expected="43")
    leaf.write_text("int64_t split_answer(void);")
    (provider / "private.h").write_text("#define PRIVATE_VALUE 40\n")
    (provider / "part one.c").write_text(
        '#include "private.h"\nstatic int local(void) { return PRIVATE_VALUE; }\n'
        'int split_base(void) { return local(); }\n')
    second = target / "part.c"
    second.write_text(
        '#include <stdint.h>\nstatic int local(void) { return 4; }\n'
        'int split_base(void);\nint64_t split_answer(void) { return split_base() + local(); }\n')
    units = 'units=["part one.c","{target}/part.c"]\n'
    manifest.write_text(base + valid + units)
    run(app, compiler, "build", "--locked")
    run(app, exe, expected="44")
    bridge = package(root, "bridge", 'import split as s; export "C" int64 total() { return s.answer(); }', ["split"])
    run(bridge, compiler, "update")
    consume(root, compiler, cc, Path(run(bridge, compiler, "build", "--locked")), 44)
    # Deliberately omit the declaration from the defining target unit.
    # Neither rejected artifact may replace the last verified result.
    prior = Path(exe).read_bytes()
    with patch_file(second, 'double split_answer(void) { return 5.0; }'):
        run(app, compiler, "build", "--locked", error="split_answer")
        run(bridge, compiler, "build", "--locked", error="split_answer")
    if Path(exe).read_bytes() != prior:
        raise AssertionError("unit rejection replaced the application")
    with patch_file(second, '#error intentional unit failure'):
        run(app, compiler, "build", "--locked", error="intentional unit failure")
        unused = package(root, "unusedunit", "import split as s; void main() {}", ["split"], "application")
        run(unused, compiler, "build")
    run(app, exe, expected="44")
    (provider / "empty.h").write_bytes(b"")
    for fields, diagnostic in (
        (valid + 'units=[]', "native.units requires"),
        (valid + 'units=["shared.h"]', "requires .c files"),
        (valid + 'units=["part one.c","part one.c"]', "duplicate native.units"),
        (valid + 'source="shared.h"', "cannot accompany"),
        ('sources=[]', "must be nonempty"),
        ('sources=["shared.h",1]', "array of nonempty paths"),
        ('sources=["shared.h","shared.h"]', "duplicate native.sources"),
        ('sources=["shared.h","empty.h"]', "invalid native source"),
        ('sources=["shared.h","missing.h"]', "inside the package"),
        ('sources=["../usesplit/meo.toml"]', "inside the package"),
        ('source="{target}/{os}/answer.h"', "inside the package"),
    ):
        manifest.write_text(base + fields)
        run(app, compiler, "build", "--locked", error=diagnostic)
    run(app, exe, expected="44")
    print("PASS independent units, ordered native sources, OS and target selection, rollback", flush=True)


def build_answer(compiler, cc, provider):
    target = ("windows-x86_64" if WINDOWS else "macos-arm64" if MAC else
              "linux-arm64" if platform.machine() in ("aarch64", "arm64") else "linux-x86_64")
    folder = provider / "native" / target
    folder.mkdir(parents=True)
    header = folder / "answer.h"
    header.write_text("#include <stdint.h>\nint64_t package_answer(void);\n")
    code = folder / "answer.c"
    code.write_text('#include "answer.h"\nint64_t package_answer(void) { return 42; }\n')
    lib = folder / ("answer.dylib" if MAC else "answer.a")
    if WINDOWS:
        build_windows_coff_archive(compiler, code, lib, folder)
    elif MAC:
        run(folder, cc, "-dynamiclib", code, "-o", lib)
    else:
        run(folder, cc, "-fPIC", "-c", code, "-o", "answer.o")
        run(folder, find_archiver(cc), "rcs", lib, "answer.o")
    return header, lib


def native_leaf(compiler, cc, provider):
    header, lib = build_answer(compiler, cc, provider)
    # Keep the installed process adapter and call both providers in one module.
    manifest = provider / "meo.toml"
    with manifest.open("a") as out:
        out.write('\nlinked_symbols=["package_answer"]\nheaders=["native/{target}/answer.h"]\n'
                  'libraries=["native/{target}/' + lib.name + '"]\n')
    (provider / "src/process/process.meo").write_text(
        'module process; extern "C" int64 package_answer(); '
        'public int64 answer() { unsafe { if (meoProcessEncodingError() == 0) { return -1; } return package_answer(); } }')
    return header, lib


def check_selective_inputs(root, compiler, cc):
    provider = package(root, "parts", """
        extern "C" int64 part();
        extern "C" int64 package_answer();
        extern "C" int64 unused();
        extern "C" int64 missing();
        public int64 answer() { unsafe { return part() + package_answer(); } }
        public int64 dormant() { unsafe { return unused() + missing(); } }
    """)
    _, lib = build_answer(compiler, cc, provider)
    header = provider / "inline.h"
    source = ("// meo:begin unused\n#error unreachable block\n// meo:end\n"
              "// meo:begin unused part\nint64_t helper(void);\n// meo:end\n"
              "// meo:begin part\nstatic int64_t part(void) { return helper(); }\n// meo:end")
    header.write_bytes(source.replace("\n", "\r\n").encode())
    (provider / "part.c").write_text("#include <stdint.h>\nint64_t helper(void) { return 2; }\n")
    manifest = provider / "meo.toml"
    config = manifest.read_text() + (
        '[native]\nsource="inline.h"\nunits=["part.c","unused.c"]\n'
        'headers=["native/{target}/answer.h","unused.h"]\n'
        'libraries=["native/{target}/' + lib.name + '","unused.a"]\n'
        'linked_symbols=["package_answer","missing"]\n[native.select]\n'
        '"part.c"=["part"]\n"unused.c"=["unused"]\n'
        '"native/{target}/answer.h"=["package_answer"]\n"unused.h"=["missing"]\n'
        '"native/{target}/' + lib.name + '"=["package_answer"]\n"unused.a"=["missing"]\n')
    manifest.write_text(config)
    app = package(root, "selectapp", """
        import parts;
        import std.console as io;
        void main() { io.print(parts.answer()); }
    """, ["parts"], "application")
    run(app, compiler, "update")
    exe = run(app, compiler, "build", "--locked")
    run(app, exe, expected="44")
    bridge = package(root, "bridge", 'import parts; export "C" int64 total() { return parts.answer(); }', ["parts"])
    consume(root, compiler, cc, Path(run(bridge, compiler, "build")), 44)
    for path in ("unused.c", "unused.h", "unused.a"):
        trigger = "part" if path.endswith(".c") else "package_answer"
        rule = '"'+path+'"='
        with patch_file(manifest, re.sub(re.escape(rule) + r'\[.*?\]', rule + '["'+trigger+'"]', config)):
            run(app, compiler, "build", "--locked", error=path)
    for malformed in ("// meo:end", "// meo:begin part", "// meo:begin part\n// meo:begin unused\n// meo:end"):
        with patch_file(header, malformed):
            run(app, compiler, "build", "--locked", error="malformed native selection block")
    with patch_file(header, source.replace("begin unused\n", "begin part\n")):
        run(app, compiler, "build", "--locked", error="unreachable block")
    run(app, exe, expected="44")
    print("PASS native blocks, units, headers, libraries, application and C consumer, rollback", flush=True)


def consume(root, compiler, cc, bundle, expected=84):
    library = bundle / ("bridge.dll" if WINDOWS else "libbridge.dylib" if MAC else "libbridge.so")
    source = root / "consumer.c"
    source.write_text("""#include "bridge.h"
int main(void) {
    meo_context *context = 0;
    int64_t value = 0;
    if (meo_p6_bridge_context_create(&context)) return 1;
    int failed = meo_p6_bridge_total(context, &value) || value != EXPECTED;
    return meo_p6_bridge_context_destroy(context) || failed;
}
""".replace("EXPECTED", str(expected)))
    client = bundle / ("consumer.exe" if WINDOWS else "consumer")
    if WINDOWS:
        build_windows_executable(compiler, client, [source, library], root, include_dirs=[bundle])
    else:
        run(root, cc, "-I", bundle, source, library, f"-Wl,-rpath,{bundle}", "-o", client)
    run(bundle, client, expected="")
    return library, bundle / "bridge.h"


def check_decoder(root, compiler, cc, provider, local):
    root.mkdir()
    local = shutil.copytree(local, root / "mynative")
    # Both packages can share one generated C file. Namespace the ordinary
    # copy once, before taking the baseline, including its include guard.
    adapter = local / "native/stream.h"
    for path in (adapter, local / "src/mynative/native.meo"):
        text = path.read_text(encoding="utf-8")
        path.write_text(text.replace("meoStream", "myStream").replace(
            "MEO_NATIVE_STREAM_H", "MY_STREAM_H"), encoding="utf-8")

    def replacement(path):
        body = path.read_text(encoding="utf-8")
        # Change only the joined two-byte scalar from cent to pound.
        marker = "    /* The wrapper checked"
        assert body.count(marker) == 1
        return body.replace(marker, """    if (size == 2 && length == 1 && ((uint8_t *)out)[0] == 194 &&
            ((const uint8_t *)in)[start] == 162) {
        ((uint8_t *)out)[1] = 163;
        return;
    }
""" + marker)

    decode = """
        int64 decoded() {
            own codec.Utf8Decoder dOwner = new codec.Utf8Decoder();
            own NativeBuffer bytesOwner = new NativeBuffer(2);
            weak NativeBuffer bytesView = bytesOwner;
            bytesOwner[0] = 194;
            if (dOwner.decode(bytesView, 0, 1) != "") { return -1; }
            try { dOwner.finish(); return -2; }
            catch (codec.NativeStringError errorValue) {
                if (errorValue.reasonValue != "utf8" || errorValue.offsetValue != 0) { return -3; }
            }
            bytesOwner[0] = 0;
            bytesOwner[1] = 162;
            string textValue2 = dOwner.decode(bytesView, 1, 1);
            dOwner.finish();
            if (textValue2 == "¢") { return 84; }
            if (textValue2 == "£") { return 85; }
            return -4;
        }
    """
    standalone = root / "single/main.meo"
    standalone.parent.mkdir()
    standalone.write_text("module single; import std.native as codec; import builtin.native as old; "
                          "import std.console { print }; " + decode.replace("new codec.", "new old.") +
                          "void main() { print(decoded()); }", encoding="utf-8")
    body = "import mynative as codec; " + decode
    app = package(root, "app", "import std.native as installed; import std.console { print }; " +
                  body + decode.replace("codec.", "installed.").replace("decoded()", "standard()") +
                  "void main() { print(decoded()); print(standard()); }", ["mynative"], "application")
    bridge = package(root, "bridge", body + 'export "C" int64 total() { return decoded(); }', ["mynative"])
    for folder in (app, bridge):
        run(folder, compiler, "update")
    installed = provider / "native/stream.h"
    fixed = [compiler, standalone, app / "meo.lock", bridge / "meo.lock"]
    for folder in (app, bridge, local, provider):
        fixed.extend([folder / "meo.toml", *folder.glob("src/*/*.meo")])
    baseline = {path: hashlib.sha256(path.read_bytes()).digest() for path in fixed}
    originals = {path: path.read_bytes() for path in (installed, adapter)}

    def verify(local_result, standard_result):
        output = root / "program.c"
        run(root, compiler, "--emit-c", standalone, output)
        code = output.read_bytes()
        if code.count(b"static int64_t meoStreamPrefix(") != 1 or b"myStreamPrefix" in code:
            raise AssertionError("Standalone decoder identity or isolation failed")
        if standard_result == 85:
            probe = root / "replacement-probe.exe"
            run(root, cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
                "-I", root, (TESTS / "memory/allocations/providers/allocation_probe.c"), "-o", probe)
            run(root, probe, expected=str(standard_result))
            sweep_utf8_allocations(probe, root, "replacement decoder")
        run(root, compiler, standalone)
        run(root, standalone.with_suffix(".exe" if WINDOWS else ""), expected=str(standard_result))
        exe = run(app, compiler, "build", "--locked")
        run(app, exe, expected=f"{local_result}\n{standard_result}")
        consume(root, compiler, cc, Path(run(bridge, compiler, "build", "--locked")), local_result)
        for path, digest in baseline.items():
            if hashlib.sha256(path.read_bytes()).digest() != digest:
                raise AssertionError(f"Replacement changed fixed input {path}")

    verify(84, 84)
    with patch_file(adapter, replacement(adapter)):
        verify(85, 84)
        assert installed.read_bytes() == originals[installed]
    # This is the temporary distribution, never the user's installation.
    with patch_file(installed, replacement(installed)):
        verify(84, 85)
        assert adapter.read_bytes() == originals[adapter]
    verify(84, 84)
    assert all(path.read_bytes() == data for path, data in originals.items())
    print("PASS decoder replacement, isolation and restoration with fixed compiler and locks", flush=True)


def check_utilities(root, compiler, provider):
    source = root / "utilities.meo"
    source.write_text("""import std.console { print };
        void main() {
            own List<string> wordsOwner = new List<string>();
            wordsOwner.add("A"); wordsOwner.add("B");
            print("true".parseBool());
            print("x".parseChar4() == 'x');
            print(wordsOwner.join("-"));
        }""")
    header = provider / "native/utilities.h"
    replacement = (header.read_text().replace("return yes;", "return !yes;")
                   .replace("value : 0;", "value + 1 : 0;"))
    join = provider / "native/join.h"
    changed_join = join.read_text().replace("if (i &&", "if (!i &&")

    def verify(expected):
        run(root, compiler, source)
        run(root, source.with_suffix(".exe" if WINDOWS else ""), expected=expected)

    with patch_file(header, replacement), patch_file(join, changed_join):
        verify("false\nfalse\n-AB")
    verify("true\ntrue\nA-B")
    print("PASS scalar parser and list join replacement and restoration", flush=True)


def check_text(root, compiler, cc, provider):
    root.mkdir()
    local = root / "mytext"
    copy_provider(provider, local, "")
    # Both the renamed and installed packages share native's error identity.
    body = """
        import mytext as local;
        import std.native as codec;
        int64 roundTrip() {
            own NativeBuffer dataOwner = new NativeBuffer(1);
            weak NativeBuffer dataView = dataOwner;
            try { int64 nValue = local.encodeUtf8("AB", dataView, 0); return -1; }
            catch (codec.NativeStringError errorValue) {
                if (errorValue.reasonValue != "range" || dataOwner[0] != 0) { return -2; }
            }
            if (local.encodeUtf8("T", dataView, 0) != 1) { return -3; }
            string resultValue = local.decodeUtf8(dataView, 0, 1);
            if (resultValue == "T") { return 84; }
            if (resultValue == "U") { return 85; }
            return -4;
        }
    """
    app = package(root, "app", "import std.console { print }; import std.text as text; " + body + """
        void main() {
            own NativeBuffer dataOwner = new NativeBuffer(1);
            weak NativeBuffer dataView = dataOwner;
            print(roundTrip());
            print(text.encodeUtf8("T", dataView, 0));
            print(text.decodeUtf8(dataView, 0, 1));
        }
    """, ["mytext"], "application")
    bridge = package(root, "bridge", body + 'export "C" int64 total() { return roundTrip(); }', ["mytext"])
    for folder in (app, bridge):
        run(folder, compiler, "update")

    def verify(expected):
        run(app, run(app, compiler, "build", "--locked"), expected=f"{expected}\n1\nT")
        consume(root, compiler, cc, Path(run(bridge, compiler, "build", "--locked")), expected)

    verify(84)
    api = local / "src/mytext/api.meo"
    # This package is pure Meo, so swap its source without changing the native adapter.
    contents = api.read_text()
    decoder = "return bytesView.readUtf8(offsetValue, lengthValue);"
    if contents.count(decoder) != 1:
        raise AssertionError("Expected one local decoder mutation target")
    with patch_file(api, contents.replace(decoder, 'return "U";')):
        verify(85)
    verify(84)
    print("PASS ordinary text package, shared error type, replacement and restoration", flush=True)


def check_native(root, compiler, cc, provider):
    # Exercise implicit discovery before a later, transitive explicit import.
    app = root / "conversion"
    app.mkdir()
    source = app / "main.meo"
    output = root / "conversion.c"
    emit = (compiler, "--emit-c", source, output)
    generic = """int64 encode<T : value>(T itemValue) {
        own NativeBuffer bytesOwner = new NativeBuffer(1);
        return bytesOwner.writeUtf8("x", 0, 0);
    }"""
    source.write_text("module conversion; " + generic + " void main() { encode(1); }")
    run(root, *emit)
    source.write_text("""module conversion;
        string duplicateItem<T : value>(T itemValue) {
            NativeConstPtr pointerValue = null;
            unsafe { return pointerValue.copyUtf8Z(1); }
        }
        void main() { duplicateItem(1); }""")
    run(root, *emit)
    source.write_text("module conversion; import std.console as io; " + generic +
                      " void main() { io.print(encode(1)); }")
    run(root, *emit)
    saved = output.read_bytes()
    api = provider / "src/native/api.meo"
    with patch_file(api, api.read_text().replace("raiseRuntimeError", "missingAdapter")):
        run(root, *emit, error="expected private void std.native.raiseRuntimeError")
        assert output.read_bytes() == saved
    with patch_file(api, api.read_text().replace("reasonValue", "category")), patch_file(source, """
        module conversion;
        import std.native as native;
        import std.console { print };
        void main() {
            own NativeBuffer bytesOwner = new NativeBuffer(1);
            try { bytesOwner.readUtf8(2, 1); }
            catch (native.NativeStringError errorValue) { print(errorValue.category); }
        }
    """):
        run(app, compiler, source)
        run(app, app / ("main.exe" if WINDOWS else "main"), expected="range")

    # Intrinsic failures must point at the user call.
    with patch_file(source, """module conversion;
        void main() {
            own NativeBuffer bytesOwner = new NativeBuffer(1);
            bytesOwner.readUtf8(2, 1);
        }
    """):
        run(app, compiler, source)
        run(app, app / ("main.exe" if WINDOWS else "main"),
            error=f"uncaught exception 'NativeStringError' at {source.resolve().as_posix()}:4")

    local = root / "mynative"
    copy_provider(provider, local, '[native]\nsource = "native/stream.h"\n')
    client = package(root, "conversionapp", """
        import mynative as local;
        import std.native as n;
        import builtin.native as old;
        import std.console { print };
        void main() {
            own NativeBuffer bytesOwner = new NativeBuffer(1);
            try { bytesOwner.writeUtf8("x", 2, 0); }
            catch (local.NativeStringError wrongValue) { print("wrong"); }
            catch (old.NativeStringError errorValue) { print(errorValue.reasonValue); }
            try { throw n.NativeStringError("shared", 0); }
            catch (old.NativeStringError sharedValue) { print(sharedValue.reasonValue); }
            try { throw local.NativeStringError("local", 0); }
            catch (local.NativeStringError localValue) { print(localValue.reasonValue); }
        }
    """, ["mynative"], "application")
    run(client, compiler, "update")
    exe = run(client, compiler, "build", "--locked")
    run(client, exe, expected="range\nshared\nlocal")
    print("PASS implicit conversion, package-owned fields, legacy and renamed error identities", flush=True)
    check_decoder(root / "replacement", compiler, cc, provider, local)


def check_net(root, compiler, provider):
    app = root / "netproof"
    app.mkdir()
    source = app / "main.meo"
    source.write_text("""module netproof;
import std.net { TcpListener, listen };
import std.console { print };
void main() {
    own TcpListener server = listen("127.0.0.1", 0);
    print(server.localPort() > 0);
}
""")
    header = provider / "native/listener.h"
    api = provider / "src/net/api.meo"
    before = hashlib.sha256(compiler.read_bytes()).digest()

    def verify(expected):
        run(app, compiler, source)
        run(app, app / ("main.exe" if WINDOWS else "main"), expected=expected)

    verify("true")
    with patch_file(header, header.read_text().replace(".value = ntohs(port)", ".value = 0")):
        verify("false")
    with patch_file(api, api.read_text().replace("int64 detail", "bool detail")):
        run(app, compiler, "--emit-c", source, app / "bad.c",
            error="expected private void std.net.raiseRuntimeError")
    changed = api.read_text().replace("string operationValue;","int64 statusValue;").replace(
        "int64 codeValue;", "string actionValue;").replace("labelValue, detail", "detail, labelValue")
    with patch_file(api, changed), patch_file(source, """
        module netproof;
        import std.net as n;
        import std.console { print };
        void main() {
            try { own n.TcpListener badOwner = n.listen("invalid", 0); }
            catch (n.NetworkError errorValue) { print(errorValue.actionValue); print(errorValue.statusValue != 0); }
        }
    """):
        verify("address\ntrue")
    verify("true")
    assert before == hashlib.sha256(compiler.read_bytes()).digest()
    # The same compiler must accept an ordinary dependency with new
    # owner, factory and method spellings. Use both providers at once.
    local = root / "transport"
    metadata = (provider / "meo.toml").read_text().split("[native]", 1)[1]
    assert "readiness" not in metadata
    metadata += (TESTS / "stdlib/network/net_legacy.toml").read_text()
    metadata = metadata.replace("TcpListener", "Server").replace("TcpStream", "Client")
    metadata = metadata.replace(" listen ", " bindLocal ").replace(" localPort ", " port ")
    metadata = metadata.replace(" connectAsync ", " dial ").replace(" acceptAsync ", " nextClient ")
    copy_provider(provider, local, "[native]" + metadata)
    (local / "src/transport/ready.meo").unlink()
    client = package(root, "transportapp", """
        import std.net as n;
        import transport { Server, Client, bindLocal, dial };
        import std.console { print };
        void main() {
            own Server server = bindLocal("127.0.0.1", 0);
            own Client senderOwner = dial("127.0.0.1", server.port(), 5000);
            own Client peerOwner = server.nextClient(5000);
            own NativeBuffer dataOwner = new NativeBuffer(1);
            weak NativeBuffer dataView = dataOwner;
            dataOwner[0] = 73;
            senderOwner.writeAsync(dataView, 0, 1, 5000);
            dataOwner[0] = 0;
            peerOwner.readAsync(dataView, 0, 1, 5000);
            print(dataOwner[0]);
            own n.TcpListener otherOwner = n.listen("127.0.0.1", 0);
            print(otherOwner.localPort() > 0);
        }
    """, ["transport"], "application")
    run(client, compiler, "update")
    def build_transport(error=None):
        return run(client, compiler, "build", "--locked", error=error)
    def run_transport(exe, expected):
        # A Windows image can stay mapped briefly after process exit. Run
        # a fresh copy so the next locked build can publish to the same path.
        if WINDOWS:
            with tempfile.TemporaryDirectory(dir=client) as folder:
                run(client, shutil.copy2(exe, folder), expected=expected)
        else:
            run(client, exe, expected=expected)

    run_transport(build_transport(), "73\ntrue")
    lock = client / "meo.lock"
    original_lock = lock.read_bytes()
    local_header = local / "native/listener.h"
    with patch_file(local_header, local_header.read_text().replace(".value = ntohs(port)", ".value = 0")):
        build_transport("conflicting native.readiness provider")
    manifest = local / "meo.toml"
    with patch_file(manifest, manifest.read_text().replace("owner Server;", "owner _Private;")):
        build_transport("cannot be public")
    with patch_file(manifest, manifest.read_text().replace("owner Server;", "owner Server; owner Server;")):
        build_transport("duplicate native.readiness owner")
    with patch_file(manifest, manifest.read_text().replace("derive Server", "derive Missing")):
        build_transport("unknown native.readiness owner")
    main = client / "src/transportapp/main.meo"
    # Give the second implementation its own C namespace and one extra
    # operation. Both reactors and both cleanup paths now run independently.
    def rename_tcp(text):
        for old, new in (("meoNet", "altNet"), ("meo_tcp", "alt_tcp"), ("MeoTcp", "AltTcp"), ("MEO_TCP", "ALT_TCP")):
            text = text.replace(old, new)
        return text

    separate = rename_tcp(local_header.read_text())
    separate += "\nstatic MeoReadyResult altTag(MeoReadyCall *c) { return (MeoReadyResult){.value = 42}; }\n"
    contract = manifest.read_text().replace("meoNet", "altNet").replace(
        "query Server port", "query Server tag altTag;\nquery Server port")
    with ExitStack() as inputs, patch_file(manifest, contract), patch_file(local_header, separate), patch_file(
            main, main.read_text().replace("print(dataOwner[0]);", "print(dataOwner[0]); print(server.tag());")):
        for path in (local / "native").rglob("*.h"):
            if path != local_header:
                inputs.enter_context(patch_file(path, rename_tcp(path.read_text())))

        def verify_tag(value):
            exe = Path(build_transport())
            run_transport(exe, f"73\n{value}\ntrue")
            assert lock.read_bytes() == original_lock
            return exe

        verify_tag(42)
        # Bind the same seven shapes from an ordinary package source unit.
        api = local / "src/transport/api.meo"
        base, metadata = re.split(r"readiness\s*=", contract, maxsplit=1)
        block = 'extern "C" readiness {\n' + metadata.split('"""')[1] + '}\n'
        with patch_file(manifest, base), patch_file(api, api.read_text() + "\n" + block):
            verify_tag(42)
            with patch_file(local_header, separate.replace(".value = 42}; }", ".value = 87}; }")):
                verify_tag(87)
            published = verify_tag(42)
            saved_source_exe = published.read_bytes()
            with patch_file(local_header, separate.replace("altTag(MeoReadyCall *c)", "altTag(int64_t c)")):
                build_transport("altTag")
            assert published.read_bytes() == saved_source_exe and lock.read_bytes() == original_lock
        with patch_file(local_header, separate.replace(".value = 42}; }", ".value = 87}; }")):
            verify_tag(87)
        restored = verify_tag(42)
        saved = restored.read_bytes()
        with patch_file(manifest, contract.replace("query Server tag", "query Missing tag")):
            build_transport("unknown native.readiness owner")
        assert restored.read_bytes() == saved and lock.read_bytes() == original_lock
        run_transport(restored, "73\n42\ntrue")
    with patch_file(main, main.read_text().replace("Client peerOwner", "n.TcpStream peerOwner")):
        build_transport("requires a direct factory initializer")
    with patch_file(main, main.read_text().replace("server.nextClient(5000)", "senderOwner")):
        build_transport("requires a direct factory initializer")
    run(client, build_transport(), expected="73\ntrue")
    assert lock.read_bytes() == original_lock
    assert before == hashlib.sha256(compiler.read_bytes()).digest()
    print("PASS ordinary readiness replacement, restoration and preserved locked output")
    print("PASS std.net replacement, reordered fields and independent renamed readiness owners")


def check_process(root, compiler, provider):
    local = root / "myargs"
    copy_provider(provider, local, '[native]\nsource="native/process.h"\n')
    app = package(root, "argapp", """
        import myargs as cli;
        import std.console { print };
        void main() {
            print(cli.argumentOr(0, "missing"));
            cli.setExitCode(cli.argumentCount());
        }
    """, ["myargs"], "application")
    run(app, compiler, "update")

    def verify(status):
        exe = run(app, compiler, "build", "--locked")
        result = subprocess.run([exe, "two words"], cwd=app, capture_output=True, text=True, timeout=30)
        if result.returncode != status or result.stdout != "two words\n" or result.stderr:
            raise AssertionError(result)

    verify(1)
    header = local / "native/process.h"
    with patch_file(header, header.read_text().replace("meo_process_set_exit_code(code);",
                                                       "meo_process_set_exit_code(code + 6);")):
        verify(7)
    verify(1)
    print("PASS ordinary process package, startup, exit replacement and restoration", flush=True)
    # The same self-spawning program must work with a renamed provider.
    source = app / "src/argapp/main.meo"
    for fixture, expected in (
        ("process_async.meo", "scheduled\ntrue\n2\ntrue\n1\n65\n1\n69\n7\ntrue\ntrue\n23\ntrue\ntrue\n23\ncancelled"),
        ("process_wait_expiry.meo", "closed\nclosed"),
    ):
        scenario = input_path(fixture).read_text()
        source.write_text(scenario.replace("module app;", "module argapp;")
                          .replace("import std.process as p;", "import myargs as p;"))
        child = Path(run(app, compiler, "build", "--locked"))
        if fixture == "process_async.meo":
            api = local / "src/myargs/api.meo"
            lock = app / "meo.lock"
            saved = child.read_bytes(), lock.read_bytes()

            def reject(error):
                run(app, compiler, "build", "--locked", error=error)
                assert (child.read_bytes(), lock.read_bytes()) == saved

            with patch_file(api, api.read_text().replace("int64 meoChildStart(", "bool meoChildStart(")):
                reject("expected int64, got bool")
            removed = header.with_suffix(".absent")
            header.rename(removed)
            try:
                reject("process.h")
            finally:
                removed.rename(header)
            child = Path(run(app, compiler, "build", "--locked"))
            assert lock.read_bytes() == saved[1]
            print("PASS invalid child API and missing adapter preserve locked output", flush=True)
        run(app, child, child, expected=expected)
    print("PASS ordinary child owner, timed readiness, streams, cancellation and exit", flush=True)


def check_filesystem(root, compiler, provider):
    local = root / "myfiles"
    copy_provider(provider, local, '[native]\nsource="native/filesystem.h"\n')
    app = package(root, "fileapp", """
        import myfiles as fs;
        import std.console { print };
        void main() {
            string pathValue = "café-水.dat";
            own NativeBuffer bytesOwner = new NativeBuffer(1);
            weak NativeBuffer bytesView = bytesOwner;
            if (!fs.exists(pathValue)) { fs.createFile(pathValue); }
            bytesOwner[0] = 201;
            print(fs.writeAt(pathValue, bytesView, 1, 0));
            bytesOwner[0] = 0;
            print(fs.readAt(pathValue, bytesView, 0));
            print(bytesOwner[0]);
            fs.truncateFile(pathValue, 4);
            print(fs.size(pathValue));
            fs.writeText("direct", "café");
            print(fs.readText("direct", 5) == "café");
            fs.saveText("direct", "saved");
            print(fs.readText("direct") == "saved");
            try { fs.readText("direct", 4); }
            catch (fs.FileError limitValue) { print(limitValue.operationValue); }
            fs.createDirectory("folder");
            fs.writeText("folder/entry", "ok");
            own List<string> namesOwner = new List<string>();
            weak List<string> namesView = &namesOwner;
            namesOwner.add("old");
            try { fs.listDirectory("folder", namesView, 0, 0); }
            catch (fs.FileError full) { print(namesOwner.contains("old")); }
            fs.listDirectory("folder", namesView, 1, 5);
            print(namesOwner.count() == 1 && namesOwner.contains("entry"));
            fs.rename("folder/entry", "folder/new");
            print(fs.readTextAsync("folder/new", 2));
            fs.removeFile("folder/new");
            fs.removeDirectory("folder");
            try { fs.createFile(pathValue); }
            catch (fs.FileError errorValue) { print(errorValue.operationValue); }
        }
    """, ["myfiles"], "application")
    run(app, compiler, "update")
    run(app, run(app, compiler, "build", "--locked"), expected="1\n1\n201\n4\ntrue\ntrue\nlimit\ntrue\ntrue\nok\nopen")
    header = local / "native/filesystem.h"
    replacement = header.read_text()
    # Change the size result and only the staged overwrite, leaving direct writes intact.
    for original, changed in (
        ("return result.operation ? -result.operation : result.count;",
         "if (result.kind == 1) return 42; return result.operation ? -result.operation : result.count;"),
        ("return fs_publish(scratch, n, bytes, size, work, space, 1);",
         'return fs_publish(scratch, n, "other", 5, work, space, 1);'),
    ):
        if replacement.count(original) != 1:
            raise AssertionError(f"Expected one filesystem mutation target: {original}")
        replacement = replacement.replace(original, changed)
    with patch_file(header, replacement):
        run(app, run(app, compiler, "build", "--locked"), expected="1\n1\n201\n42\ntrue\nfalse\nlimit\ntrue\ntrue\nok\nopen")
    print("PASS renamed filesystem package and native replacement", flush=True)


def check_console_dependencies(root, compiler, packages):
    # Check the real import graph before adding the synthetic process dependency.
    project = package(root, "echo", """
        import std.console as io;
        void main() { io.LineResult line = io.readLine(); if (line.available) { io.write(line.value); } else { io.write("EOF"); } }
    """, kind="application")
    run(project, compiler, "update")
    lock = project / "meo.lock"
    original = lock.read_bytes()

    def verify(expected):
        exe = Path(run(project, compiler, "build", "--locked"))
        result = subprocess.run([exe], input=b"A\n", capture_output=True, cwd=project, timeout=30)
        if (result.returncode, result.stdout, result.stderr) != (0, expected, b""):
            raise AssertionError(result)
        if lock.read_bytes() != original:
            raise AssertionError("Provider change modified application lock")
        return exe

    verify(b"A")
    api = packages / "text/src/text/api.meo"
    # Seeing C requires both the decoder and the encoder to be called.
    changed = api.read_text()
    for target, replacement in (
        ("return bytesView.readUtf8(offsetValue, lengthValue);", 'return "B";'),
        ("return bytesView.writeUtf8(textValue2, 0, offsetValue);",
         'if (textValue2 == "B") { bytesView[0] = 67; return 1; } return 0;'),
    ):
        if changed.count(target) != 1:
            raise AssertionError(f"Expected one text mutation target: {target}")
        changed = changed.replace(target, replacement)
    with patch_file(api, changed):
        verify(b"C")
    exe = verify(b"A")
    previous = exe.read_bytes()
    manifest = packages / "text/meo.toml"
    with patch_file(manifest, re.sub(r"stdlib_revision\s*=\s*\d+", "stdlib_revision = 999", manifest.read_text())):
        run(project, compiler, "build", "--locked", error="incompatible standard library revision")
    if exe.read_bytes() != previous or lock.read_bytes() != original:
        raise AssertionError("Failed text dependency changed the application or lock")
    print("PASS console-only consumer, text dependency replacement and failed build preservation", flush=True)


def check_standalone_mixed(root, compiler, cc):
    """The raw driver must use the same unit discovery as a created project."""
    # This installation belongs exclusively to the temporary units-only test.
    provider = compiler.parent / "stdlib/process"
    header, lib = build_answer(compiler, cc, provider)
    (provider / "native/mixed.c").write_text(
        f'#include "{header.relative_to(provider / "native").as_posix()}"\n'
        'int64_t bridge(void) { return package_answer(); }\n')
    with (provider / "meo.toml").open("a") as manifest:
        manifest.write('\nunits=["native/mixed.c"]\nlinked_symbols=["package_answer"]\n'
                       'headers=["native/{target}/answer.h"]\n'
                       f'libraries=["native/{{target}}/{lib.name}"]\n')
        if MAC:
            manifest.write('[native.platform.macos]\nframeworks=["CoreFoundation"]\n')
    with (provider / "native/process.h").open("a") as api:
        api.write("\nint64_t bridge(void);\n")
    (provider / "src/process/process.meo").write_text(
        'module process;\nextern "C" int64 package_answer();\nextern "C" int64 bridge();\n'
        'public int64 answer() { unsafe { return bridge(); } }\n')
    source = root / "standalone/main.meo"
    source.parent.mkdir()
    source.write_text('module standalone; import std.process as p; import std.console as io;\n'
                      'void main() { io.print(p.answer()); }\n')
    run(root, compiler, source)
    run(root, source.with_suffix(".exe" if WINDOWS else ""), expected="42")
    print("PASS standalone installed mixed provider with only a C caller", flush=True)


def check_standalone_units(root, compiler, console):
    project = root / "singleunit"
    project.mkdir()
    source = project / "main.meo"
    source.write_text("module singleunit; import std.console as io; void main() { io.print(io.unitValue()); }")
    entry = console / "src/console/console.meo"
    header = console / "native/console.h"
    manifest = console / "meo.toml"
    unit = console / "native/extra.c"
    unit.write_text("#include <stdint.h>\nint64_t extra_value(void) { return 73; }")
    body = entry.read_text() + '\nextern "C" int64 extra_value();\npublic int64 unitValue() { unsafe { return extra_value(); } }\n'
    try:
        with patch_file(entry, body), patch_file(header, header.read_text() + "\nint64_t extra_value(void);\n"), \
                patch_file(manifest, manifest.read_text() + '\nunits=["native/extra.c"]\n'):
            run(root, compiler, source)
            run(root, source.with_suffix(".exe" if WINDOWS else ""), expected="73")
    finally:
        unit.unlink()
    print("PASS standalone installed standard package with independent C unit", flush=True)


def check_unused_imports(root, compiler):
    """An unused binding still participates in the import graph."""
    app = package(root, "importcheck", "import helper as h; void main() {}", kind="application")
    main = app / "src/importcheck/main.meo"
    helper = app / "src/helper/api.meo"
    helper.parent.mkdir()
    helper.write_text("""module helper;
        import std.console { print };
        class State { static int64 valueData = initialize(); }
        int64 initialize() { print("initialized"); return 7; }
        public int64 read() { return State.valueData; }
    """)
    run(app, compiler, "update")

    def build(error=None):
        return run(app, compiler, "build", "--locked", error=error)

    exe = Path(build())
    run(app, exe, expected="")
    saved = exe.read_bytes()
    for body, diagnostic in [
        ("import missing;", "could not resolve module 'missing'"),
        ("import importcheck;", "circular import"),
        ("class Node {} class Box { own Node childOwner; }", "own requires a local or static root"),
        ('int64 invalid() { return "bad"; }', "expected int64, got string"),
    ]:
        with patch_file(helper, "module helper; " + body):
            build(diagnostic)
    for imports, diagnostic in [
        ("import helper { initialize };", "private to module 'helper'"),
        ("import helper { missing };", "has no declaration 'missing'"),
        ("import helper as h; import std.console as h;", "duplicate import binding 'h'"),
        ("import std.console { missing };", "has no declaration 'missing'"),
    ]:
        with patch_file(main, "module importcheck; " + imports + " void main() {}"):
            build(diagnostic)
    if exe.read_bytes() != saved:
        raise AssertionError("Invalid unused import replaced the previous executable")
    with patch_file(main, "module importcheck; import helper as h; void main() { h.read(); h.read(); }"):
        run(app, build(), expected="initialized")

    # Declared providers must resolve even when the native adapter is never selected.
    source = root / "unused.meo"
    output = root / "unused.c"
    manifest = compiler.parent / "stdlib/console/meo.toml"
    emit = (compiler, "--emit-c", source, output)
    original = manifest.read_text()
    source.write_text("import std.console as io; void main() {}")
    with patch_file(manifest, re.sub(r"stdlib_revision\s*=\s*\d+", "stdlib_revision = 999", original)):
        run(root, *emit, error="incompatible standard library revision")
    with patch_file(manifest, original.replace("native/console.h", "native/absent.h")):
        run(root, *emit)
        source.write_text('import std.console as io; void main() { io.print("ok"); }')
        run(root, *emit, error="cannot read native.source")
    print("PASS unused import validation, lazy initialization and native selection", flush=True)


def check_source_discovery(root, compiler):
    app = package(root, "discovery", "import std.console { print }; void main() { print(total()); }",
                  kind="application")
    src = app / "src"
    module = src / "discovery"
    (src / "empty").mkdir()
    (src / "unused").mkdir()
    (src / "unused/bad.meo").write_bytes(b"\0")
    for i in reversed(range(8)):
        (module / f"part{i}.meo").write_text(f"module discovery; int64 part{i}() {{ return {i}; }}")
    extra = module / "sum.meo"
    extra.write_text("module discovery; int64 total() { return part0() + part7(); }")
    run(app, compiler, "update")
    run(app, run(app, compiler, "build", "--locked"), expected="7")
    extra.rename(module / "sum.txt")
    (module / "new.meo").write_text("module discovery; int64 total() { return part6(); }")
    run(app, run(app, compiler, "build", "--locked"), expected="6")
    print("PASS lazy module reads and fresh source lists across locked builds", flush=True)


def check(root, compiler, cc):
    from tests.interop.providers import embedded_native_tests
    embedded_native_tests.check(cc)
    check_source_discovery(root, compiler)
    check_unused_imports(root, compiler)
    check_split_provider(root / "independent units", compiler, cc)
    packages = compiler.parent / "stdlib"
    console, process = packages / "console", packages / "process"
    check_standalone_units(root, compiler, console)
    check_net(root, compiler, packages / "net")
    check_process(root, compiler, process)
    from tests.stdlib.process import process_reactor_tests
    process_reactor_tests.run(compiler, cc)
    check_filesystem(root, compiler, packages / "filesystem")
    check_console_dependencies(root, compiler, packages)
    check_utilities(root, compiler, packages / "text")
    check_text(root / "text-proof", compiler, cc, packages / "text")
    check_native(root, compiler, cc, packages / "native")
    header, lib = native_leaf(compiler, cc, process)
    entry = console / "src/console/console.meo"
    entry.write_text("module console; import std.process as dep; "
                     "int64 hidden() { return dep.answer(); } "
                     "public int64 indirect() { return hidden(); } "
                     'public void signalError() { throw ConsoleError("probe", 42, -1); }')
    manifest = console / "meo.toml"
    original = manifest.read_text()
    explicit = original + '\n[dependencies]\nprocess={path="../process"}\n'
    project = root / "standalone"
    project.mkdir()
    source = project / "main.meo"
    generated = root / "out.c"
    source.write_text("module standalone; import std.console as io; import builtin.console as old; "
                      "void main() { try { old.signalError(); } "
                      "catch (io.ConsoleError errorValue) { io.print(old.indirect() + errorValue.codeValue); } }")
    emit = (compiler, "--emit-c", source, generated)
    run(root, *emit)
    program = generated.read_bytes()
    adapters = (b"static int64_t meoConsoleWrite(",)
    if b"meoConsoleRead(" in program or b"meoChildDrop(" in program:
        raise AssertionError("unused input or child implementation")
    if b"meoStreamPrefix(" in program:
        raise AssertionError("Console output pulled in the streaming decoder")
    if any(program.count(symbol) != 1 for symbol in adapters) or b"package_answer(" not in program:
        raise AssertionError("Missing transitive call or duplicate provider")
    run(root, compiler, source)
    standalone = source.with_suffix(".exe" if WINDOWS else "")
    run(root, standalone, expected="84")
    dead = ("module standalone; import std.console as io; "
            "void unused() { io.print(io.indirect()); unused(); } void main() {}")
    with patch_file(source, dead):
        run(root, *emit)
        unused = generated.read_bytes()
        if any(symbol in unused for symbol in (*adapters, b"package_answer(", b"meoChildDrop(",
                                               b"meoStreamPrefix(", b"unused_0(")):
            raise AssertionError("Unused provider emitted")
    print("PASS standalone implicit provider, alias deduplication and unused code", flush=True)

    # Exercise an ordinary copy with its own transitive standard dependency.
    local = root / "myconsole"
    copy_provider(console, local, '[native]\nsource="native/console.h"\n')
    client = package(root, "client", "import myconsole as io; void main() { io.print(io.indirect()); }",
                     ["myconsole"], "application")

    def build(folder, error=None):
        return Path(run(folder, compiler, "build", "--locked", error=error))

    run(client, compiler, "update")
    run(client, build(client), expected="42")
    native = local / "native/console.h"
    changed = native.read_text().replace("const char *bytes = data;",
                                         'const char *bytes = "replacement"; count = 11;')
    with patch_file(native, changed):
        run(client, build(client), expected="replacement")
        run(root, compiler, source)
        run(root, standalone, expected="84")
    run(client, build(client), expected="42")
    print("PASS renamed package, native replacement, isolation and restoration", flush=True)

    # The same provider now has a declared edge as well as an import edge.
    manifest.write_text(explicit)
    package(root, "left", "import std.console as io; public int64 value() { return io.indirect(); }")
    package(root, "right", "import builtin.console as io; public int64 value() { return io.indirect(); }")
    imports = "import left; import right; "
    deps = ("left", "right")
    app = package(root, "demo", imports + "import std.console { print }; "
                  "void main() { print(left.value() + right.value()); }", deps, "application")
    bridge = package(root, "bridge", imports +
                     'export "C" int64 total() { return left.value() + right.value(); }', deps)
    locks = {}
    for folder in (app, bridge):
        run(folder, compiler, "update")
        lock = folder / "meo.lock"
        locks[lock] = lock.read_bytes()
        if any(name in locks[lock] for name in (b"console", b"process", b"stdlib")):
            raise AssertionError(f"Standard provider leaked into {lock}")
    exe = build(app)
    run(app, exe, expected="84")
    library, api = consume(root, compiler, cc, build(bridge))
    print("PASS locked diamond dependency, application and C library consumer", flush=True)

    run(root, *emit)
    saved = {p: p.read_bytes() for p in (exe, library, api, generated, standalone)}
    for path, message in ((header, "native.headers path"), (lib, "native.libraries path")):
        hidden = path.rename(path.with_suffix(".absent"))
        try:
            with patch_file(source, dead):
                run(root, compiler, "--emit-c", source, root / "dead.c")
            run(root, *emit, error=message)
            build(app, message)
            build(bridge, message)
        finally:
            hidden.rename(path)
    for body, error in [
        ("import std.console { hidden }; void main() {}", "private to module"),
        ("import std.console { answer }; void main() {}", "has no declaration"),
        ("import left; import process; void main() {}", "could not resolve module"),
    ]:
        with patch_file(app / "src/demo/main.meo", "module demo; " + body):
            build(app, error)
    process_manifest = process / "meo.toml"
    mixed = process_manifest.read_text()
    for replacement, diagnostic in [
        ("", "requires native.linked_symbols"),
        ('linked_symbols="package_answer"', "native.linked_symbols requires"),
        ('linked_symbols=[]', "native.linked_symbols requires"),
        ('linked_symbols=[42]', "native.linked_symbols expects"),
        ('linked_symbols=["package_answer", "package_answer"]', "duplicate native.linked_symbols"),
        ('linked_symbols=["answer"]', "is not an external function"),
        ('linked_symbols=["meoConsoleWrite"]', "is not an external function"),
    ]:
        with patch_file(process_manifest, mixed.replace('linked_symbols=["package_answer"]', replacement)):
            run(root, *emit, error=diagnostic)
            build(app, diagnostic)
    with patch_file(header, header.read_text().replace("int64_t package_answer", "void package_answer")):
        result = subprocess.run([compiler, source], cwd=root, capture_output=True, text=True, timeout=90)
        if result.returncode != 1 or not result.stderr.strip():
            raise AssertionError(f"Mixed provider header mismatch was not diagnosed: {result}")
    print("PASS mixed provider declarations, module identity and header validation", flush=True)
    mismatch = re.sub(r"stdlib_revision\s*=\s*\d+", "stdlib_revision = 999", process_manifest.read_text())
    with patch_file(process_manifest, mismatch):
        for folder in (app, bridge):
            build(folder, "incompatible standard library revision")
        run(root, *emit, error="incompatible standard library revision")
    with patch_file(process_manifest, process_manifest.read_text() +
                    '\n[dependencies]\nconsole={path="../console"}\n'):
        build(app, "dependency cycle")
    with patch_file(process / "src/process/process.meo", "module process; import builtin.console;"):
        build(app, "circular import")
    with patch_file(manifest, original + '\n[dependencies]\ndemo={path="../../../demo"}\n'):
        build(app, "standard package escapes the installed standard library")
    for path, data in {**locks, **saved}.items():
        if path.read_bytes() != data:
            raise AssertionError(f"Failed build changed {path}")
    print("PASS missing inputs, visibility, cycles, distribution isolation and preserved outputs", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--replacement-only", action="store_true",
                        help="Exercise staged filesystem writes and console text provider replacement")
    parser.add_argument("--units-only", action="store_true",
                        help="Exercise split, mixed and conditionally selected native units")
    parser.add_argument("--utilities-only", action="store_true",
                        help="Exercise package parser and list join replacement and restoration")
    parser.add_argument("--native-only", action="store_true",
                        help="Exercise implicit, transitive, renamed and replaced native providers")
    parser.add_argument("--process-only", action="store_true",
                        help="Exercise renamed process and child providers")
    parser.add_argument("--readiness-only", action="store_true",
                        help="Exercise independent readiness providers and locked replacement")
    args = parser.parse_args()
    installed = args.compiler.resolve()
    with tempfile.TemporaryDirectory(prefix="meo independence ") as directory, ExitStack() as stack:
        root = Path(directory)
        tools = root / "tools"
        tools.mkdir()
        compiler = Path(shutil.copy2(installed, tools / installed.name))
        shutil.copytree(installed.parent / "stdlib", tools / "stdlib")
        if WINDOWS:
            from tests.stdlib.packages.package_build_tests import junction
            for name in ("llvm", "mingw"):
                stack.enter_context(junction(tools / name, installed.parent / name))
        if args.replacement_only:
            check_filesystem(root, compiler, tools / "stdlib/filesystem")
            check_console_dependencies(root, compiler, tools / "stdlib")
            check_text(root / "text-proof", compiler, args.cc.resolve(), tools / "stdlib/text")
            return
        if args.units_only:
            check_split_provider(root / "independent units", compiler, args.cc.resolve())
            check_selective_inputs(root / "selection", compiler, args.cc.resolve())
            check_standalone_mixed(root, compiler, args.cc.resolve())
            return
        if args.process_only:
            check_process(root, compiler, tools / "stdlib/process")
            return
        if args.readiness_only:
            check_net(root, compiler, tools / "stdlib/net")
            return
        if args.utilities_only:
            check_utilities(root, compiler, tools / "stdlib/text")
            return
        if args.native_only:
            check_native(root, compiler, args.cc.resolve(), tools / "stdlib/native")
            return
        check_selective_inputs(root / "selection", compiler, args.cc.resolve())
        check(root, compiler, args.cc.resolve())


if __name__ == "__main__":
    main()

