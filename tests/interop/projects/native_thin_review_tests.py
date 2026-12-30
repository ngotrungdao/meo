"""Offline GNU thin input review on all hosts, independent of linker support."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
import tests

import argparse
import json
import os
import sys
import tempfile

from tests.interop.projects.native_delivery_tests import TOOL, WINDOWS, run
from tests.interop.projects.native_project_tests import MAC, digest, project_files, published, put
from tests.interop.projects.native_thin_fixture import thin_archive

from native_review import thin_members


def check_format():
    obj = bytes(32)
    entries = [("dir/é.o", obj), ("a b.o", obj)]
    for pad in (b"\n", b"\0"):
        data = thin_archive(entries, symbols=[b"_x", b"_ab"], pad=pad)
        expected = [(name, len(blob)) for name, blob in entries]
        if thin_members(data) != expected:
            raise RuntimeError("thin name or size changed")
        # Both metadata blocks have one byte of alignment. Exclude the
        # padding from each declared size without moving the headers.
        external = bytearray(data)
        for pos in (56, 56 + 60 + int(data[56:66])):
            size = int(data[pos:pos + 10])
            external[pos:pos + 10] = f"{size - 1:<10}".encode()
        if thin_members(bytes(external)) != expected:
            raise RuntimeError("thin archive external padding")

    invalid = [
        data[:7], data[:-1], data[:68] + b"\xff" * 4 + data[72:],
        data[:72] + b"\0" * 4 + data[76:],
        data[:-60] + b"/0".ljust(16) + data[-44:],
        data[:-12] + b"4294967295" + data[-2:],
        data.replace(b"dir/", b"di\xff/"),
        thin_archive(entries, symbols=[b"_x", b"_x"]),
        thin_archive([entries[0], entries[0]]),
    ]
    for name in ("/abs.o", "../up.o", "a/../b.o", "./a.o", "a//b", "C:/a.o",
                 "a\\b.o", "a:b", "a\tb", "a\x7fb", "a\0b"):
        invalid.append(thin_archive([(name, obj)]))
    for item in invalid:
        try:
            thin_members(item)
        except ValueError:
            continue
        raise RuntimeError(f"accepted malformed thin archive {item!r}")
    print("PASS thin review metadata, padding and path policy", flush=True)


def check_project(compiler, work, gnu_ar):
    def tool(action, error=None):
        run(sys.executable, "-B", TOOL, "--root", root, "--compiler", compiler,
            action, "addapp", pin, cwd=work, env=env, error=error)

    env = dict(os.environ)
    env.pop("MEO_CLANG", None)
    root = work / "original"
    app, pkg = project_files(compiler, root, "unit", True, env)
    if run(compiler, "run", cwd=app, env=env) != "9":
        raise RuntimeError("bad initial product")
    previous = published(app)

    target = {"win32": "windows-x86_64", "linux": "linux-x86_64",
              "darwin": "macos-arm64"}[sys.platform]
    selected = "adder/native/" + target
    base = root / selected
    (base / "objects").mkdir(parents=True)
    other = pkg / "native" / ("linux-x86_64" if MAC else "macos-arm64")
    other.mkdir()
    (other / "provider.a").write_bytes(b"!<thin>\ninvalid unselected archive")
    cc = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
    flags = (["--no-default-config", "--target=x86_64-w64-windows-gnu",
              "--sysroot=" + str(compiler.parent / "mingw")] if WINDOWS else ["-fPIC"])
    put(pkg / "unused.c", "int unused(void) { return 12; }\n")
    entries = []
    for name in ("add", "unused"):
        obj = f"objects/{name}.o"
        run(cc, *flags, "-c", pkg / (name + ".c"), "-o", base / obj, cwd=pkg, env=env)
        entries.append((obj, (base / obj).read_bytes()))
    symbols = [b"simple_add", b"unused"]
    if MAC:
        symbols = [b"_" + name for name in symbols]
    if gnu_ar:
        run(gnu_ar.resolve(strict=True), "rcsT", "provider.a", *(name for name, _ in entries),
            cwd=base, env=env)
        original = (base / "provider.a").read_bytes()
        print("Using external GNU ar for the review fixture", flush=True)
    else:
        original = thin_archive(entries, symbols=symbols)
        (base / "provider.a").write_bytes(original)
    manifest = pkg / "meo.toml"
    declaration = (manifest.read_text().split("[native]")[0] +
                   '[native]\nheaders=["add.h"]\nlibraries=["native/{target}/provider.a"]\n'
                   '[native.select]\n"native/{target}/provider.a"=["simple_add"]\n')
    put(manifest, declaration)
    run(compiler, "update", cwd=app, env=env)
    lock = (app / "meo.lock").read_bytes()
    pin = work / "inventory.json"
    tool("pin")
    saved = pin.read_bytes()
    report = json.loads(saved)
    archive_key = selected + "/provider.a"
    keys = [selected + "/" + obj for obj, _ in entries]
    if (report["thin_members"] != {archive_key: keys} or
            list(report["selection"]) != [archive_key] or
            any(report["inputs"][key] != digest(root / key) for key in [archive_key, *keys])):
        raise RuntimeError(report)
    root = root.rename(work / "relocated")
    app, base = root / "addapp", root / selected
    manifest = root / "adder/meo.toml"
    archive = root / archive_key
    tool("verify")
    tool("pin")
    if saved != pin.read_bytes():
        raise RuntimeError("relocation changed a pin")
    del report["thin_members"]
    put(pin, json.dumps(report))
    tool("verify", "inventory drift: thin_members")
    pin.write_bytes(saved)

    # Even the member the linker would skip must be reviewed.
    member = root / keys[1]
    before = member.read_bytes()
    replacement = base / "replacement.o"
    replacement.write_bytes(before[:-1] + bytes([before[-1] ^ 1]))
    replacement.replace(member)
    for action in ("verify", "build"):
        tool(action, "inventory drift: " + keys[1])
    if archive.read_bytes() != original:
        raise RuntimeError("object edit changed archive bytes")
    member.unlink()
    tool("verify", "objects/unused.o")
    member.mkdir()
    tool("pin", "regular thin member")
    member.rmdir()
    member.write_bytes(before[:-1])
    tool("pin", "thin member size changed")
    member.write_bytes(b"!<arch>\n" + before[8:])
    tool("pin", "nested archive")
    member.unlink()
    replacement.write_bytes(before)
    os.link(replacement, member)
    tool("pin", "one link")
    member.unlink()
    if not WINDOWS:
        member.symlink_to(replacement)
        tool("pin", "linked thin input")
        member.unlink()
    replacement.replace(member)
    if not WINDOWS:
        objects = base / "objects"
        directory = objects.rename(base / "actual")
        objects.symlink_to(directory, target_is_directory=True)
        tool("pin", "linked thin input")
        objects.unlink()
        directory.rename(objects)
    os.link(archive, base / "alias.a")
    tool("pin", "thin archive with one link")
    (base / "alias.a").unlink()
    archive.write_bytes(original[:-1])
    tool("pin", "invalid thin archive")
    archive.write_bytes(original)
    (base / "duplicate.a").write_bytes(original)
    put(manifest, declaration.replace('provider.a"]', 'provider.a","native/{target}/duplicate.a"]', 1))
    tool("pin", "duplicate thin member")
    put(manifest, declaration)
    tool("verify")
    if (pin.read_bytes() != saved or (app / "meo.lock").read_bytes() != lock or
            not previous or published(app) != previous):
        raise RuntimeError("review changed pin, lock or existing products")
    from tests.interop.projects.native_archive_expansion_tests import references, wide
    inner, positions = wide([data for _, data in entries], symbols)
    container = base / "inner.a"
    container.write_bytes(inner)
    archive.write_bytes(references([("inner.a", data) for _, data in entries], symbols, positions))
    tool("pin")
    tool("verify")
    container.write_bytes(inner[:-2] + bytes([inner[-2] ^ 1]) + inner[-1:])
    tool("verify", "inventory drift: " + selected + "/inner.a")
    container.write_bytes(inner)
    tool("verify")
    archive.write_bytes(original)
    pin.write_bytes(saved)
    tool("verify")
    print("PASS transitive review and changed inner archive", flush=True)
    print("PASS thin review selection, relocation, member drift, rejection and repair", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--gnu-ar", type=Path, help="create the review fixture with a native GNU ar")
    args = parser.parse_args()
    check_format()
    with tempfile.TemporaryDirectory(prefix="meo thin review ") as folder:
        check_project(args.compiler.resolve(strict=True), Path(folder).resolve(), args.gnu_ar)
