"""Link real archives through a created project and an exported Meo library.

On macOS arm64, --thin compares two external Mach-O members with their
ordinary archive. It accepts the same SDK selection as the framework tests.
"""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

from tests.interop.providers.native_analysis_tests import _snapshot, open_diagnostics
from tests.interop.projects.native_delivery_tests import WINDOWS, example, run
from tests.interop.projects.native_project_tests import EXTERN, MAC, digest, indexed_archive, project_files, published, put
from tests.stdlib.packages.package_independence_tests import consume, package


def archives(compiler, cc, pkg, env, *,
             add="int archive_step(int); int archive_add(int x,int y) { return archive_step(x+y); }"):
    flags = (["--no-default-config", "--target=x86_64-w64-windows-gnu",
              "--sysroot=" + str(compiler.parent / "mingw")] if WINDOWS else ["-fPIC"])

    def archive(name, members):
        objects, entries = [], []
        for symbol, body in members:
            source = pkg / (symbol + ".c")
            obj = source.with_suffix(".o")
            put(source, body + "\n")
            run(cc, *flags, "-c", source, "-o", obj, cwd=pkg, env=env)
            entries.append((symbol.encode(), len(objects)))
            objects.append(obj)
        path = pkg / name
        if MAC:
            run("/usr/bin/ar", "rcs", path, *objects, cwd=pkg, env=env)
        else:
            path.write_bytes(indexed_archive([p.read_bytes() for p in objects], entries))
        return path

    # Extracting all objects would introduce the unresolved orphan reference.
    top = archive("top.a", [
        ("archive_add", add),
        ("unused", "int orphan(void); int unused(void) { return orphan(); }")])
    leaf = archive("leaf.a", [("archive_step", "int archive_step(int value) { return value + 1; }")])
    return top, leaf


def incompatible(pkg, data):
    # Keep the archive index and member offsets intact. Change only the CPU.
    obj = (pkg / "archive_add.o").read_bytes()
    offset, cpu = ((4, bytes.fromhex("07000001")) if MAC else
                   (0, b"\x4c\x01") if WINDOWS else (18, b"\xb7\x00"))
    start = data.index(obj) + offset
    if data[start:start + len(cpu)] == cpu:
        raise RuntimeError("wrong test architecture")
    return data[:start] + cpu + data[start + len(cpu):]


def exercise(compiler, root):
    cc = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
    app, pkg = example(compiler, root / "project", "shared")
    shared = next(pkg.glob("adder.dll" if WINDOWS else "libadder.*"))
    stage = root / "staging"
    stage.mkdir()
    env = dict(os.environ, TMPDIR=str(stage), TEMP=str(stage), TMP=str(stage))
    env.pop("MEO_CLANG", None)
    env.pop("MEO_TRACE_NATIVE_BYTES", None)
    top, leaf = archives(compiler, cc, pkg, env)
    manifest, entry = pkg / "meo.toml", pkg / "src/adder/main.meo"
    static = EXTERN.replace("simple_add", "archive_add")
    put(pkg / "bridge.h", "int bridge_sum(int,int);\n")
    put(pkg / "add.h", "int archive_add(int,int);\nint simple_add(int,int);\n")
    base = ('[package]\nname="adder"\nkind="library"\n[native]\n'
            'source="bridge.h"\nunits=["bridge.c"]\nheaders=["add.h"]\n')

    def configure(mixed):
        libraries = [top.name, leaf.name]
        symbols = ["archive_add"]
        expr = "archive_add(x,y)"
        if mixed:
            libraries.append(shared.name)
            symbols.append("simple_add")
            expr = f"simple_add({expr}, 2)"
        put(manifest, base + f"libraries={json.dumps(libraries)}\nlinked_symbols={json.dumps(symbols)}\n")
        put(pkg / "bridge.c", '#include "add.h"\nint bridge_sum(int x,int y) { return ' + expr + '; }\n')
        put(entry, "module adder;\n" + static + (EXTERN if mixed else "") +
            'extern "C" c_int bridge_sum(c_int aValue, c_int bValue);\n'
            'public int64 sum() { unsafe { return bridge_sum(4,5); } }\n')

    configure(False)
    bridge = package(app.parent, "bridge", 'import adder; export "C" int64 total() { return adder.sum(); }',
                     ["adder"])
    before = _snapshot(app.parent)
    if (run(compiler, "check", cwd=app, env=env) or open_diagnostics(compiler, app, env)
            or before != _snapshot(app.parent)):
        raise RuntimeError("archive analysis changed project or produced diagnostics")
    original = top.read_bytes()
    duplicate = pkg / "second.a"
    duplicate.write_bytes(original)
    config = manifest.read_text(encoding="utf8")
    cases = [
        ("missing file", None, "native.libraries path 'top.a'"),
        ("malformed", original[:20], "native library 1"),
        ("wrong target", incompatible(pkg, original), "incompatible"),
        ("missing definition", original.replace(b"archive_add", b"archive_bad"),
         "no explicitly supplied native library provides 'archive_add'"),
        ("duplicate", original, "multiple explicitly supplied native libraries provide 'archive_add'"),
    ]
    report = dict(platform=sys.platform, compiler=digest(compiler),
                  inputs={p.name: digest(p) for p in (top, leaf, shared)}, modes={})

    for mode in ("release", "debug", "library"):
        where = bridge if mode == "library" else app
        flags = ["--debug"] if mode == "debug" else []

        def build():
            product = Path(run(compiler, "build", *flags, cwd=where, env=env))
            if mode == "library":
                consume(root, compiler, cc, product, expected=10)
            elif run(product, cwd=root, env=env) != "10":
                raise RuntimeError("wrong static output")
            if any(stage.iterdir()):
                raise RuntimeError(list(stage.iterdir()))

        build()
        if mode == "release" and run(compiler, "run", cwd=app, env=env) != "10":
            raise RuntimeError("meo run did not call the archive")
        saved = published(where)
        if mode == "debug" and "debug/addapp.meodbg.json" not in saved:
            raise RuntimeError(saved)
        for label, data, message in cases:
            if data is None:
                top.unlink()
            elif label == "duplicate":
                put(manifest, config.replace('"top.a"', '"top.a", "second.a"'))
            else:
                top.write_bytes(data)
            paths = set(root.rglob("*"))
            try:
                rejected = subprocess.run([compiler, "build", *flags], cwd=where, env=env,
                                          text=True, capture_output=True, timeout=120)
                preserved = "previous bundles preserved" if mode == "library" else "previous executable preserved"
                if (rejected.returncode != 1 or rejected.stdout or message not in rejected.stderr
                        or preserved not in rejected.stderr or saved != published(where)
                        or paths != set(root.rglob("*")) or any(stage.iterdir())):
                    raise RuntimeError((mode, label, rejected, list(stage.iterdir())))
            finally:
                top.write_bytes(original)
                put(manifest, config)
        build()
        report["modes"][mode] = dict(output=10, rejected=[case[0] for case in cases],
                                     preserved=saved, repaired=published(where))
        print("PASS archive transitive call, unused member, rollback and repair", mode, flush=True)

    configure(True)
    from tests.interop.projects.native_thin_fixture import thin_archive
    names = ("archive_add", "unused")
    thin = thin_archive([(s + ".o", (pkg / (s + ".o")).read_bytes()) for s in names],
                        symbols=[(("_" if MAC else "") + s).encode() for s in names])
    for mode, flags in (("release", []), ("debug", ["--debug"])):
        product = Path(run(compiler, "build", *flags, cwd=app, env=env))
        shutil.copy2(shared, product.parent)
        runtime = dict(env)
        if sys.platform == "linux":
            runtime["LD_LIBRARY_PATH"] = str(product.parent)
        if (run(product, cwd=root, env=runtime) != "12" or
                (not flags and run(compiler, "run", cwd=app, env=runtime) != "12") or any(stage.iterdir())):
            raise RuntimeError("wrong mixed output or temporary files")
        report["modes"][mode]["mixed_output"] = 12
        top.write_bytes(thin)
        try:
            product = Path(run(compiler, "build", *flags, cwd=app, env=env))
            if run(product, cwd=root, env=runtime) != "12" or any(stage.iterdir()):
                raise RuntimeError("thin and shared providers changed the result")
            report["modes"][mode]["thin_mixed_output"] = 12
        finally:
            top.write_bytes(original)
        print("PASS ordinary and thin archives with a shared provider", mode, flush=True)
    if MAC:
        # A dylib consumer resolves the dynamic part next to the exporting
        # library. The archive portion must remain inside the library.
        bundle = Path(run(compiler, "build", cwd=bridge, env=env))
        shutil.copy2(shared, bundle)
        consume(root, compiler, cc, bundle, expected=12)
        if any(stage.iterdir()):
            raise RuntimeError(list(stage.iterdir()))
        report["modes"]["library"]["mixed_output"] = 12
        print("PASS macOS static and dynamic library C consumer", flush=True)
    return report


THIN_SYMBOLS = (b"_archive_add", b"_unused")


def thin_link_probe(root, cc):
    """Observe the actual linker inputs after archive capture and staging."""
    probe = root / "clang-thin"
    put(probe, f"#!{sys.executable}\nclang = {str(cc)!r}\n" + r"""
import os, sys
from pathlib import Path

args = sys.argv[1:]
if '-nostdlib' in args and '-o' in args and '-c' not in args:
    member = Path(os.environ['MEO_TEST_MEMBER'])
    if 'MEO_TEST_REPLACE' not in os.environ:
        member.with_suffix('.unexpected-link').touch()
        sys.exit('invalid archive reached the linker')
    if any(str(member.parent.parent) in arg for arg in args):
        sys.exit('original thin input path reached the linker')
    found = 0
    for arg in args:
        if not arg.startswith('/dev/fd/'):
            continue
        fd = int(Path(arg).name)
        magic = os.pread(fd, 8, 0)
        if magic == b'!<thin>\n':
            sys.exit('thin descriptor reached the linker')
        if magic == b'!<arch>\n':
            info = os.fstat(fd)
            data = os.pread(fd, info.st_size, 0)
            if b'_archive_add\0' in data and b'_unused\0' in data:
                if info.st_nlink or b'__.SYMDEF' not in data:
                    sys.exit('provider was not a private indexed archive')
                found += 1
    if found != 1:
        sys.exit('expected one captured archive with both definitions')
    os.replace(os.environ['MEO_TEST_REPLACE'], member)
os.execv(clang, [clang, *args])
""")
    probe.chmod(0o755)
    return probe


def damaged_thin_archives(top, entries, ordinary):
    """Keep object sizes and the rest of the index valid for each bad path."""
    from tests.interop.projects.native_thin_fixture import thin_archive

    original = top.read_bytes()
    directory = top.parent
    (name, obj), (_, unused) = entries

    def replace(offset, data):
        return original[:offset] + data + original[offset + len(data):]

    # Eight-byte magic, sixty-byte header, four-byte BE count and offsets.
    first = int.from_bytes(original[72:76], "big")
    yield "huge index count", replace(68, b"\xff" * 4), None
    yield "index offset outside archive", replace(72, b"\xff" * 4), None
    yield "index offset into header", replace(72, (first + 1).to_bytes(4, "big")), None
    yield "index points to wrong object", replace(72, original[76:80] + original[72:76]), None
    yield "unused definition missing", original.replace(b"_unused\0", b"_absent\0"), None
    yield "name offset into path", replace(first, b"/1"), None
    yield "name offset outside table", replace(first, b"/999999"), None
    yield "truncated header", original[:-1], None
    yield "malformed UTF-8", replace(original.index(name.encode()), b"\xff"), None
    yield "missing name terminator", replace(original.index(name.encode()) + len(name.encode()), b"!!"), None
    yield "stale member size", replace(first + 48, f"{len(obj) + 1:<10}".encode()), name
    yield "oversized packed archive", replace(first + 48, b"4294967200"), None

    # Make the escaped and aliased objects otherwise usable. A failed
    # lookup alone would not prove containment or no-follow behavior.
    (directory.parent / "outside.o").write_bytes(obj)
    (directory.parent.parent / "escaped.o").write_bytes(obj)
    (directory / "alias.o").symlink_to(name)
    (directory / "alias dir").symlink_to(Path(name).parent, target_is_directory=True)
    (directory / "shared.o").write_bytes(obj)
    os.link(directory / "shared.o", directory / "hardlink.o")
    os.mkfifo(directory / "pipe.o")
    for label, path in (
        ("absolute", str(directory / name)), ("package escape", "../../escaped.o"),
        ("parent component", "../outside.o"), ("dot component", "./" + name),
        ("empty component", name.replace("/", "//")), ("backslash", name.replace("/", "\\")),
        ("drive", "C:object.o"), ("control", "object\t.o"),
    ):
        yield label, thin_archive([(path, obj), entries[1]], symbols=THIN_SYMBOLS), None
    for label, path in (
        ("symlink", "alias.o"), ("directory symlink", "alias dir/" + Path(name).name),
        ("hard link", "hardlink.o"), ("directory", str(Path(name).parent)), ("FIFO", "pipe.o"),
    ):
        yield label, thin_archive([(path, obj), entries[1]], symbols=THIN_SYMBOLS), path
    yield "repeated member", thin_archive([entries[0], entries[0]], symbols=THIN_SYMBOLS), None
    # Even an unselected member must be captured and verified.
    for label, data in (
        ("wrong CPU", unused[:4] + bytes.fromhex("07000001") + unused[8:]),
        ("nested archive", ordinary), ("nested thin archive", original),
    ):
        (directory / "bad.o").write_bytes(data)
        yield label, thin_archive([entries[0], ("bad.o", data)], symbols=THIN_SYMBOLS), "bad.o"


def exercise_thin(compiler, root):
    from tests.interop.projects.native_framework_project_tests import DRAW, mac_image, mac_sdk
    from tests.interop.projects.native_thin_fixture import thin_archive

    stage = root / "staging"
    stage.mkdir()
    env = dict(os.environ, TMPDIR=str(stage), TEMP=str(stage), TMP=str(stage))
    env.pop("MEO_TRACE_NATIVE_BYTES", None)
    cc, sdk, info = mac_sdk(root, compiler, env)
    app, pkg = project_files(compiler, root / "project", "unit", True, env)
    shared = pkg / "libadder.dylib"
    run(cc, "-dynamiclib", "-install_name", "@loader_path/" + shared.name,
        "add.c", "-o", shared, cwd=pkg, env=env)
    # Keep the offscreen renderer private so only archive_add is indexed.
    add = DRAW.replace("int draw_button(void)", "static int draw_button(void)") + """
#include <CoreFoundation/CFString.h>
int archive_step(int);
int archive_add(int x, int y) {
    if (!CFStringGetTypeID() || draw_button() != 4) return -100;
    return archive_step(x + y);
}
"""
    ordinary, leaf = archives(compiler, cc, pkg, env, add=add)
    top = pkg / "vendor/top.a"
    objects = top.parent / "members π"
    objects.mkdir(parents=True)
    member = (pkg / "archive_add.o").rename(objects / "selected member.o")
    unused = (pkg / "unused.o").rename(objects / "unused.o")
    entries = [(p.relative_to(top.parent).as_posix(), p.read_bytes()) for p in (member, unused)]
    thin = thin_archive(entries, symbols=THIN_SYMBOLS)
    top.write_bytes(thin)
    manifest = pkg / "meo.toml"
    config = ('[package]\nname="adder"\nkind="library"\n[native]\nheaders=["add.h"]\n'
              'libraries=["vendor/top.a","leaf.a","libadder.dylib"]\n'
              '[native.platform.macos]\nframeworks=["CoreGraphics","CoreFoundation"]\n')
    put(manifest, config)
    put(pkg / "add.h", "int archive_add(int,int);\nint simple_add(int,int);\n")
    put(pkg / "src/adder/main.meo", "module adder;\n" + EXTERN.replace("simple_add", "archive_add") + EXTERN +
        "public int64 sum() { unsafe { return simple_add(archive_add(4,5),2); } }\n")
    bridge = package(app.parent, "bridge", 'import adder; export "C" int64 total() { return adder.sum(); }',
                     ["adder"])
    report = dict(platform=sys.platform, compiler=digest(compiler), sdk=info, modes={},
                  inputs={p.relative_to(pkg).as_posix(): digest(p)
                          for p in (ordinary, top, member, unused, leaf, shared)})
    # Analysis must stay independent of the backend and the external files.
    checked = entries[0][1]
    member.unlink()
    try:
        quiet = dict(env, MEO_CLANG=str(root / "missing-clang"))
        before = _snapshot(app.parent)
        if (run(compiler, "check", cwd=app, env=quiet) or open_diagnostics(compiler, app, quiet)
                or before != _snapshot(app.parent)):
            raise RuntimeError("analysis modified project or required external object")
    finally:
        member.write_bytes(checked)
    probe = thin_link_probe(root, cc)
    observe = dict(env, MEO_CLANG=str(probe), SDKROOT=str(sdk), MEO_TEST_MEMBER=str(member))
    stale = checked.replace(b"_archive_add\0", b"_archive_bad\0")
    if stale == checked:
        raise RuntimeError("selected member did not define archive_add")

    def bindings(record):
        return {k: v for k, v in record["providers"].items() if k != "dsym_uuid"}

    for mode in ("release", "debug", "library"):
        where = bridge if mode == "library" else app
        flags = ["--debug"] if mode == "debug" else []

        def build(environment):
            product = Path(run(compiler, "build", *flags, cwd=where, env=environment))
            shutil.copy2(shared, product if mode == "library" else product.parent)
            if mode == "library":
                image, _ = consume(root, compiler, cc, product, expected=12)
            else:
                image = product
                if run(product, cwd=root, env=env) != "12":
                    raise RuntimeError(("wrong archive result", mode))
            providers = mac_image(image, mode, True, False, info, env, False)
            if any(stage.iterdir()):
                raise RuntimeError(list(stage.iterdir()))
            return dict(output=12, image=digest(image), providers=providers)

        top.write_bytes(ordinary.read_bytes())
        baseline = build(env)
        top.write_bytes(thin)
        replacement = root / "replacement.o"
        replacement.write_bytes(stale)
        rejected = []

        def reject(label, path=None, archive="vendor/top.a"):
            paths = set(root.rglob("*"))
            result = subprocess.run([compiler, "build", *flags], cwd=where, env=observe,
                                    text=True, capture_output=True, timeout=30)
            preserved = "previous bundles preserved" if mode == "library" else "previous executable preserved"
            required = [preserved]
            if archive:
                required.extend(("thin archive", archive))
            else:
                required.append("multiple explicitly supplied native libraries provide 'archive_add'")
            if path:
                required.append(path)
            if (result.returncode != 1 or result.stdout or any(s not in result.stderr for s in required)
                    or published(where) != saved or paths != set(root.rglob("*")) or any(stage.iterdir())):
                raise RuntimeError((mode, label, result, list(stage.iterdir())))
            rejected.append(label)

        try:
            captured = build(dict(observe, MEO_TEST_REPLACE=str(replacement)))
            if replacement.exists() or member.read_bytes() != stale or top.read_bytes() != thin:
                raise RuntimeError("capture probe did not atomically replace just the object")
            saved = published(where)
            if not saved or (mode == "debug" and "debug/addapp.meodbg.json" not in saved):
                raise RuntimeError(("missing published product", mode, saved))
            reject("stale definition", entries[0][0])
            member.unlink()
            reject("missing selected member", entries[0][0])
        finally:
            member.write_bytes(checked)
        unused.rename(root / "unused.o")
        try:
            reject("missing unused member", entries[1][0])
        finally:
            (root / "unused.o").rename(unused)
        if mode == "release":
            try:
                for label, data, path in damaged_thin_archives(top, entries, ordinary.read_bytes()):
                    top.write_bytes(data)
                    reject(label, path)
            finally:
                top.write_bytes(thin)
            alias = root / "alias.a"
            os.link(top, alias)
            try:
                reject("hard-linked thin archive")
            finally:
                alias.unlink()
            # No selected symbol overlaps here. Only the external file identity does.
            other = top.with_name("other.a")
            other.write_bytes(thin_archive([entries[1]], symbols=THIN_SYMBOLS[1:]))
            try:
                put(manifest, config.replace('"leaf.a"', '"vendor/other.a","leaf.a"'))
                reject("member shared between archives", entries[1][0], "vendor/other.a")
                put(manifest, config.replace('"leaf.a"', '"top.a","leaf.a"'))
                reject("duplicate provider", archive=None)
            finally:
                put(manifest, config)
        repaired = build(env)
        for result in (captured, repaired):
            if bindings(result) != bindings(baseline):
                raise RuntimeError(("archive import providers changed", mode, result, baseline))
        if mode == "release" and (run(compiler, "run", cwd=app, env=env) != "12" or any(stage.iterdir())):
            raise RuntimeError("meo run did not use the repaired archive")
        report["modes"][mode] = dict(ordinary=baseline, captured=captured, rejected=rejected,
                                     preserved=saved, repaired=repaired)
        print("PASS ordinary and thin archives, capture, providers, rollback and repair", mode, flush=True)
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--thin", action="store_true", help="compare macOS arm64 GNU thin and ordinary archives")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    if args.thin and not MAC:
        parser.error("--thin requires the macOS arm64 driver")
    with tempfile.TemporaryDirectory(prefix="meo archives ") as folder:
        test = exercise_thin if args.thin else exercise
        result = test(args.compiler.resolve(strict=True), Path(folder).resolve())
    if args.report:
        args.report.write_text(json.dumps(result, indent=2) + "\n", encoding="utf8")
