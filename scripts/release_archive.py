"""Stage a host candidate once and verify its complete file inventory."""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import platform
import re
import stat
import subprocess
import sys
import tempfile
import zipfile

from distribution import MANIFEST, file_digest, set_digest, stdlib_revision, verify_install
from package_vscode_extension import read_package
from package_windows_toolchain import LLDB_DIGESTS, LLDB_PACKAGE, NOTICES, verify_toolchain

ROOT = Path(__file__).resolve().parents[1]
HOSTS = {"windows-x64": "zip", "linux-x64": "zip", "macos-arm64": "zip"}
sys.path.insert(0, str(ROOT / "scripts"))
from compiler_fingerprint import fingerprint
NOTICES_IN_TREE = {"LICENSE": "LICENSE", "notices/tomlc17/LICENSE": "third_party/tomlc17/LICENSE",
                   "notices/REDISTRIBUTION.md": "meow/docs/guides/redistribution.md",
                   "notices/tomlc17/UPSTREAM": "third_party/tomlc17/UPSTREAM"}


def tagged_revision():
    def git(*args):
        return subprocess.check_output(["git", *args], cwd=ROOT, text=True).strip()
    tag = "v" + read_package()["version"]
    head = git("rev-parse", "HEAD")
    if head != git("rev-parse", "--verify", "refs/tags/" + tag + "^{commit}"):
        raise RuntimeError("HEAD is not the release tag " + tag)
    if git("status", "--porcelain", "--untracked-files=normal"):
        raise RuntimeError("release source has local changes")
    return head


def host():
    key = (sys.platform, platform.machine().lower())
    return {("win32", "amd64"): "windows-x64", ("linux", "x86_64"): "linux-x64",
            ("darwin", "arm64"): "macos-arm64"}[key]


def filename(target):
    return "meo-{}-{}.{}".format(read_package()["version"], target, HOSTS[target])


def checked_name(name):
    if (not name or name == "." or PurePosixPath(name).as_posix() != name or
            ".." in PurePosixPath(name).parts or name.startswith("/") or "\\" in name or ":" in name):
        raise RuntimeError("invalid release path: " + name)


def link_record(name, value):
    # Only relative links inside the installation are portable.
    if value.startswith("/") or "\\" in value or ":" in value:
        raise RuntimeError(f"external link: {name} -> {value}")
    depth = len(PurePosixPath(name).parts)-1
    for part in PurePosixPath(value).parts:
        depth += -1 if part == ".." else 1
        if depth < 0:
            raise RuntimeError("link leaves installation: " + name)
    return "link:" + value


def payload(install, target):
    windows = target == "windows-x64"
    binary = "meo.exe" if windows else "meo"
    yield binary, install / binary
    package_tool = "meo-package.exe" if windows else "meo-package"
    yield package_tool, install / package_tool
    meow = "meow.exe" if windows else "meow"
    yield "meow/" + meow, install / "meow" / meow
    author = "meo-bind.exe" if windows else "meo-bind"
    if (install / author).is_file():
        yield author, install / author
    for folder in ("catalogue", "templates", "adapters", "packages"):
        source = ROOT / "meow" / folder
        for path in sorted(source.rglob("*")):
            if path.is_symlink() or path.is_file():
                yield "meow/" + path.relative_to(ROOT / "meow").as_posix(), path
    yield "meow/bootstrap/compiler-pin.json", install / "meow/bootstrap/compiler-pin.json"
    for name, relative in NOTICES_IN_TREE.items():
        yield name, ROOT / relative
    folders = ["stdlib", "llvm"]
    if windows:
        folders.append("mingw")
    for folder in folders:
        for path in sorted((install / folder).rglob("*")):
            if path.is_symlink() or path.is_file():
                yield path.relative_to(install).as_posix(), path


def verify_author(stream, target, expected):
    """Check the pinned author and its executable header without launching it."""
    prefix = stream.read(65536)
    digest = hashlib.sha256(prefix)
    for block in iter(lambda: stream.read(1024 * 1024), b""):
        digest.update(block)
    actual = digest.hexdigest()
    if expected is not None and actual != expected:
        raise RuntimeError("author digest differs from the selected build")
    if target == "windows-x64":
        pe = int.from_bytes(prefix[60:64], "little")
        valid = (prefix.startswith(b"MZ") and pe >= 64 and
                 prefix[pe:pe+6] == b"PE\0\0\x64\x86" and prefix[pe+24:pe+26] == b"\x0b\x02")
    elif target == "linux-x64":
        valid = prefix.startswith(b"\x7fELF\x02\x01") and prefix[18:20] == b"\x3e\0" and prefix[16:18] in (b"\x02\0", b"\x03\0")
    elif target == "macos-arm64":
        valid = prefix.startswith(b"\xcf\xfa\xed\xfe\x0c\0\0\x01") and prefix[12:16] == b"\x02\0\0\0"
    else:
        valid = False
    if not valid:
        raise RuntimeError("author executable does not match " + target)
    return actual


def check_author_install(install, target, expected):
    path = install / ("meo-bind.exe" if target == "windows-x64" else "meo-bind")
    if path.is_symlink() or not path.is_file() or not os.access(path, os.X_OK):
        raise RuntimeError("selected author is missing or not executable")
    with path.open("rb") as stream:
        verify_author(stream, target, expected)


def package(install, output, *, author_sha256=None, revision=None):
    target = host()
    windows = target == "windows-x64"
    if output.name != filename(target):
        raise RuntimeError("expected " + filename(target))
    selected = install / ("meo-bind.exe" if windows else "meo-bind")
    if author_sha256 is None and selected.is_file() and not selected.is_symlink():
        author_sha256 = file_digest(selected)
    if selected.is_symlink():
        raise RuntimeError("unexpected author symlink")
    if author_sha256 is not None:
        check_author_install(install, target, author_sha256)
    verified = verify_install(install, ROOT)
    if windows:
        verify_toolchain(install)
    output.parent.mkdir(parents=True, exist_ok=True)
    if output.exists():
        raise FileExistsError(f"candidate already staged: {output}")
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        staged = Path(temp) / output.name
        writer = zipfile.ZipFile(staged, "x", zipfile.ZIP_DEFLATED)
        hashes = {}
        with writer:
            for name, path in payload(install, target):
                checked_name(name)
                if path.is_symlink():
                    if windows:
                        raise RuntimeError("unexpected Windows link " + name)
                    link = os.readlink(path)
                    hashes[name] = link_record(name, link)
                    info = zipfile.ZipInfo(name)
                    info.create_system = 3
                    info.external_attr = (stat.S_IFLNK | 0o777) << 16
                    writer.writestr(info, link.encode("utf-8"))
                else:
                    hashes[name] = file_digest(path)
                    writer.write(path, name)
            record = {"version": read_package()["version"], "host": target, "revision": revision,
                      "set_sha256": verified["set_sha256"], "payload_sha256": set_digest(hashes)}
            data = (json.dumps(record, sort_keys=True) + "\n").encode()
            writer.writestr("release.json", data)
        result = archive_record(staged, author_sha256=author_sha256)
        staged.replace(output)
    print(json.dumps(result, indent=2), flush=True)


def archive_record(path, *, author_sha256=None):
    target = next((k for k in HOSTS if path.name == filename(k)), None)
    if not target:
        raise RuntimeError("unknown archive version or host: " + path.name)
    windows = target == "windows-x64"
    binary = "meo.exe" if windows else "meo"
    hashes, metadata, sizes, modes = {}, {}, {}, {}
    manifest = "stdlib/" + MANIFEST

    author = "meo-bind.exe" if windows else "meo-bind"

    def consume(name, size, stream, link=None):
        checked_name(name)
        if name in sizes:
            raise RuntimeError("duplicate entry: " + name)
        sizes[name] = size
        if name == author:
            if link is not None:
                raise RuntimeError("unexpected author symlink")
            hashes[name] = verify_author(stream, target, author_sha256)
            return
        if link is not None:
            hashes[name] = link_record(name, link)
            return
        digest = hashlib.sha256()
        if name in ("release.json", manifest, "llvm/toolchain.json",
                    "meow/bootstrap/compiler-pin.json"):
            data = stream.read()
            metadata[name] = json.loads(data)
            digest.update(data)
        else:
            for data in iter(lambda: stream.read(1024*1024), b""):
                digest.update(data)
        if name != "release.json":
            hashes[name] = digest.hexdigest()

    with zipfile.ZipFile(path) as archive:
        for entry in archive.infolist():
            mode = entry.external_attr >> 16
            kind = stat.S_IFMT(mode)
            if entry.is_dir():
                continue
            if kind == stat.S_IFLNK:
                if windows:
                    raise RuntimeError("unexpected Windows link " + entry.filename)
                link = archive.read(entry).decode("utf-8")
                modes[entry.filename] = mode
                consume(entry.filename, 0, None, link)
            elif kind not in (0, stat.S_IFREG):
                raise RuntimeError("unsupported ZIP entry: " + entry.filename)
            else:
                with archive.open(entry) as data:
                    modes[entry.filename] = mode
                    consume(entry.filename, entry.file_size, data)
    if windows:
        tools = metadata["llvm/toolchain.json"]
        if tools["profile"] != "full" or tools["lldb_package"] != LLDB_PACKAGE:
            raise RuntimeError("wrong Windows debugger profile")
        expected = {"llvm/" + k: v for k, v in tools["sha256"].items()}
        if expected != {k: v for k, v in hashes.items() if k.startswith(("llvm/bin/", "llvm/licenses/"))}:
            raise RuntimeError("Windows binary or notice differs from its inventory")
        for key, value in LLDB_DIGESTS.items():
            if hashes.get("llvm/" + key) != value:
                raise RuntimeError("wrong debugger component: " + key)
        for name in NOTICES + ("lldb", "xz"):
            if not any(sizes[k] for k in sizes if k.startswith("llvm/licenses/" + name + "/")):
                raise RuntimeError("missing Windows notice: " + name)
    else:
        if target in ("linux-x64", "macos-arm64"):
            for name in ("llvm/bin/clang", "llvm/bin/clang.real", "llvm/bin/lldb-dap",
                         "llvm/bin/lldb-server", "llvm/TOOLCHAIN.txt"):
                if not sizes.get(name):
                    raise RuntimeError("missing bundled tool " + name)
            linker = "llvm/bin/ld64.lld" if target == "macos-arm64" else "llvm/bin/ld.lld"
            if not sizes.get(linker):
                raise RuntimeError("missing bundled tool " + linker)
        if target == "linux-x64":
            for name in ("llvm/bin/clang", "llvm/bin/clang.real", "llvm/bin/ld.lld", "llvm/TOOLCHAIN.txt"):
                if not sizes.get(name):
                    raise RuntimeError("missing bundled tool " + name)
            # The release builder uses the Ubuntu compiler and sysroot.
            for package in ("clang-", "lld-", "libc6-dev.", "libgcc-s1.", "linux-libc-dev."):
                if not any(size and name.startswith("llvm/licenses/" + package)
                           for name, size in sizes.items()):
                    raise RuntimeError("missing Linux toolchain notice: " + package)
        elif any(name not in {binary, author, "meo-package", "release.json", *NOTICES_IN_TREE}
                 and not name.startswith(("stdlib/", "llvm/", "meow/")) for name in sizes):
            raise RuntimeError("unexpected macOS archive path")
        if target == "macos-arm64" and any(name.startswith("llvm/sysroot/") for name in sizes):
            raise RuntimeError("Apple SDK files must not be redistributed")
    unicode_file = "stdlib/regex/src/regex/unicode.meo"
    if hashes.get(unicode_file) != file_digest(ROOT / unicode_file):
        raise RuntimeError("missing or changed Unicode property data and license")
    for name, relative in NOTICES_IN_TREE.items():
        if hashes.get(name) != file_digest(ROOT / relative):
            raise RuntimeError("missing or stale notice: " + name)
    if author_sha256 is not None and author not in hashes:
        raise RuntimeError("selected author missing from archive")
    info = metadata[manifest]
    parts = info["components"]
    if (parts["compiler"]["path"] != binary or parts["compiler"]["sha256"] != hashes[binary]
            or parts["compiler"]["bytes"] != sizes[binary] or info["format"] != 1
            or info["stdlib_revision"] != stdlib_revision(ROOT)
            or info["set_sha256"] != set_digest(parts)):
        raise RuntimeError("compiler or revision differs from distribution manifest")
    library = hashlib.sha256()
    names = sorted(k for k in hashes if k.startswith("stdlib/") and
                   k not in (manifest, "stdlib/.meo-stdlib"))
    for name in names:
        library.update(name[7:].encode() + b"\0" + hashes[name].encode() + b"\n")
    if parts["installed_library"] != {"sha256": library.hexdigest(), "files": len(names)}:
        raise RuntimeError("standard library differs from distribution manifest")
    version = read_package()["version"]
    revision = metadata["release.json"].get("revision")
    if revision is not None and not re.fullmatch(r"[a-f0-9]{40}|[a-f0-9]{64}", revision):
        raise RuntimeError("invalid release commit")
    if metadata["release.json"] != {"version": version, "host": target, "revision": revision,
                                    "set_sha256": info["set_sha256"], "payload_sha256": set_digest(hashes)}:
        raise RuntimeError("archive contents, version or host differ from release manifest")
    meow = "meow/meow.exe" if windows else "meow/meow"
    if meow not in sizes:
        raise RuntimeError("Meow executable missing from host archive")
    package_tool = "meo-package.exe" if windows else "meo-package"
    if package_tool not in sizes:
        raise RuntimeError("shared package tool missing from host archive")
    with zipfile.ZipFile(path) as archive:
        with archive.open(meow) as stream:
            meow_sha256 = verify_author(stream, target, hashes[meow])
        with archive.open(package_tool) as stream:
            package_tool_sha256 = verify_author(stream, target, hashes[package_tool])
    for folder in ("catalogue", "templates", "adapters", "packages"):
        source_root = ROOT / "meow" / folder
        expected = {"meow/" + item.relative_to(ROOT / "meow").as_posix(): file_digest(item)
                    for item in source_root.rglob("*") if item.is_file() and not item.is_symlink()}
        if any(hashes.get(name) != digest for name, digest in expected.items()):
            raise RuntimeError("Meow source assets differ: " + folder)
    pin = metadata["meow/bootstrap/compiler-pin.json"]
    source_fingerprint = fingerprint(ROOT)
    if (pin.get("schema") != 1 or set(pin.get("hosts", {})) != {target} or
            any(spec.get("compiler_inputs") != source_fingerprint
                for spec in pin["hosts"].values())):
        raise RuntimeError("Meow compiler pin is stale for tagged Meo inputs")
    spec = pin["hosts"].get(target)
    if not spec or spec.get("executable") != binary:
        raise RuntimeError("Meow pin has no seed for this archive host")
    identity = spec["executable"] + "\n"
    for item in spec["files"]:
        name = item["path"]
        if hashes.get(name) != item["sha256"]:
            raise RuntimeError("Meow compiler seed differs from archive: " + name)
        identity += name + "\t" + item["sha256"] + "\n"
    if hashlib.sha256(identity.encode()).hexdigest() != spec["id"]:
        raise RuntimeError("Meow compiler pin identity is invalid")
    if spec["toolchain_env"] == "MEO_TOOLCHAIN_ROOT":
        for item in spec["toolchain_files"]:
            if hashes.get(item["path"]) != item["sha256"]:
                raise RuntimeError("Meow compiler toolchain differs from archive: " + item["path"])
    else:
        tools = spec["toolchain_files"]
        if len(tools) != 1 or tools[0]["path"] != "" or hashes.get("llvm/bin/clang") != tools[0]["sha256"]:
            raise RuntimeError("Meow Clang toolchain pin differs from archive")
    expected_meow = {"meow/" + item.relative_to(ROOT / "meow").as_posix()
                     for folder in ("catalogue", "templates", "adapters", "packages")
                     for item in (ROOT / "meow" / folder).rglob("*")
                     if item.is_file()}
    expected_meow.update((meow, "meow/bootstrap/compiler-pin.json"))
    actual_meow = {name for name in sizes if name.startswith("meow/")}
    if actual_meow != expected_meow:
        raise RuntimeError("Meow archive asset set differs from the selected release inputs")
    if not windows:
        executable_names = {binary, author, package_tool, meow,
                            "llvm/bin/clang", "llvm/bin/clang.real",
                            "llvm/bin/lldb-dap", "llvm/bin/lldb-server",
                            "llvm/bin/ld.lld", "llvm/bin/ld64.lld"}
        for name in executable_names.intersection(sizes):
            if not modes.get(name, 0) & 0o111:
                raise RuntimeError("archived tool is not executable: " + name)
    return {"file": path.name, "installed_bytes": sum(sizes.values()), "revision": revision,
            "author_sha256": hashes.get(author),
            "compressed_bytes": path.stat().st_size, "sha256": file_digest(path),
            "compiler_sha256": hashes[binary], "meow_sha256": meow_sha256,
            "package_tool_sha256": package_tool_sha256,
            "stdlib_revision": info["stdlib_revision"],
            "set_sha256": info["set_sha256"], "payload_sha256": set_digest(hashes)}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True, help="New candidate directory")
    parser.add_argument("--author-sha256", help="require the matching fresh author from the build step")
    parser.add_argument("--tagged", action="store_true", help="require clean source at the matching local tag")
    args = parser.parse_args()
    expected = args.author_sha256
    if expected is not None and len(expected) != 64:
        parser.error("missing or invalid author digest")
    package(args.install.resolve(), args.output.resolve() / filename(host()), author_sha256=expected,
            revision=tagged_revision() if args.tagged else None)
