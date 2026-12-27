"""Build and atomically publish a reviewed C binding package."""
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from embed_basic import tomllib
from native_author import read_document, validated
from native_bindings import render
from native_contracts import require
from native_types import IDENT


FORMAT = "meo-c-bindings-1"


def manifest(root):
    file = root / "meo.toml"
    return tomllib.loads(file.read_text(encoding="utf8"))


def file_hash(path):
    with path.open("rb") as stream:
        h = hashlib.sha256()
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def capture(tool, report, module, package):
    root = tool.header_package
    prefix = root.relative_to(tool.root)
    originals = {}
    for key, expected in report["inputs"].items():
        if key.startswith("@install/") or Path(key).is_absolute():
            continue
        relative = Path(key).relative_to(prefix)
        src, dst = root / relative, package / relative
        require(src.resolve(strict=True).is_relative_to(root), f"outside package: {key}")
        originals[src] = expected
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dst)
        require(file_hash(dst) == expected, f"{key}: changed while staging")
    source = root / "src"
    require(source.is_dir(), "expected author-maintained package src")
    for path in source.rglob("*.meo"):
        require(path.resolve(strict=True).is_relative_to(root), f"outside package: {path}")
        dst = package / path.relative_to(root)
        require(not dst.exists(), f"colliding author file: {path}")
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, dst)
        originals[path] = file_hash(dst)
    for relative in manifest(root)["native"].get("include_dirs", []):
        directory = (package / relative).resolve()
        require(directory.is_relative_to(package), "invalid package include directory")
        directory.mkdir(parents=True, exist_ok=True)
    require((package / "src" / module).is_dir(), "missing author module")
    originals[tool.root / report["provider"]["path"]] = report["provider"]["sha256"]
    return originals


def generated_location(row, diagnostic):
    for file, key in (("meo", "meo"), ("h", "header"), ("c", "unit")):
        start = row.get(key + "_line")
        if not start:
            continue
        end = row.get(key + "_end", start)
        if any(start <= int(line) <= end for line in re.findall(rf"bindings\.{file}:(\d+):", diagnostic)):
            return True
    return False


def validate(compiler, work, package, module, rows):
    """Force a reference to every exported C symbol even for otherwise dead Meo calls."""
    def run(cwd, *args):
        result = subprocess.run([compiler, *args], cwd=cwd, stdin=subprocess.DEVNULL,
                                capture_output=True, text=True, encoding="utf8", errors="replace")
        if result.returncode:
            error = result.stderr or result.stdout
            for symbol, row in rows.items():
                if "event_for" in row and symbol in error:
                    error += f'\n{row["source"]}: functions.{symbol}'
                if "external" not in row:
                    continue
                methods = row.get("exports", {})
                if (row["external"] in error or row["local"] in error or
                        any(key in error or name in error for key, name in methods.items()) or
                        generated_location(row, error)):
                    error += f'\n{row["source"]}: functions.{symbol}'
            raise ValueError(error.strip())

    run(work, "create", "cli", "verifybindings")
    app = work / "verifybindings"
    check = work / "check"
    shutil.copytree(package, check)
    probe = "meo_verify_" + module
    with (check / "bindings.h").open("a", encoding="utf8") as file:
        file.write(f"int {probe}(void);\n")
    with (check / "bindings.c").open("a", encoding="utf8") as file:
        file.write(f"\nint {probe}(void) {{\n")
        for index, row in enumerate(rows.values()):
            if "external" in row:
                exports = row["exports"].values() if "exports" in row else [row["external"]]
                for i, name in enumerate(exports):
                    file.write(f"    __typeof__(&{name}) volatile ref{index}_{i} = &{name};\n")
        file.write("    return 1;\n}\n")
    with (check / "src" / module / "bindings.meo").open("a", encoding="utf8") as file:
        file.write(f'extern "C" c_int {probe}();\npublic int64 verifyBindings() {{ '
                   f'unsafe {{ return {probe}(); }} }}\n')
    with (app / "meo.toml").open("a", encoding="utf8") as file:
        file.write(f'\n[dependencies]\n{module}={{path="../check"}}\n')
    (app / "src/verifybindings/main.meo").write_text(
        f'module verifybindings;\nimport {module} as pkg;\nvoid main() {{ pkg.verifyBindings(); }}\n',
        encoding="utf8")
    run(app, "build")


def commit(tool, header, approved, destination, encode):
    report, contracts = validated(tool, header, approved)
    root = tool.header_package
    config = manifest(root)
    package, native = config.get("package", {}), config.get("native", {})
    module = package.get("name", "")
    require(package.get("kind") == "library" and IDENT.fullmatch(module) and module[0].isalpha(),
            "expected a named library package")
    require(not config.get("dependencies") and
            not native.keys() - {"source", "headers", "units", "defines", "include_dirs",
                                  "libraries", "linked_symbols"} and
            native.get("source") == "bindings.h" and native.get("headers") == ["bindings.h"] and
            "bindings.c" in native.get("units", []),
            "expected a self-contained library with source bindings.h and units including bindings.c")
    relative = (tool.root / report["discovery"]["entry"]).relative_to(root).as_posix()
    require(re.fullmatch(r"[a-zA-Z0-9_./ -]+", relative), "unsupported entry header path")
    files, rows = render(module, relative, report, contracts)
    for name in files:
        require(not os.path.lexists(root / name), f"{name}: would shadow an author file")
    destination = destination.resolve()
    require(not destination.is_relative_to(root), "publish outside the author package")
    destination.mkdir(parents=True, exist_ok=True)
    pointer = destination / "current.json"
    require(not pointer.is_symlink(), "unrelated publication pointer")
    if pointer.exists():
        previous = read_document(pointer)
        require(previous.get("format") == FORMAT and previous.get("module") == module,
                "unrelated publication pointer")
    with tempfile.TemporaryDirectory(prefix=".stage-", dir=destination) as scratch:
        work = Path(scratch)
        image = work / "image"
        target = image / module
        sources = capture(tool, report, module, target)
        for name, data in files.items():
            require(not (target / name).exists(), f"{name}: colliding generated input")
            (target / name).write_bytes(data)
        (image / "bindings.json").write_bytes(encode(rows))
        validate(tool.compiler, work, target, module, rows)
        for src, expected in sources.items():
            require(file_hash(src) == expected, f"{src}: changed during validation")
        final = destination / ("release-" + work.name[7:])
        data = encode(dict(format=FORMAT, image=final.name, module=module, review=approved["review_id"]))
        pending = work / "next.json"
        pending.write_bytes(data)
        try:
            image.rename(final)
            os.replace(pending, pointer)
        except BaseException:
            if not image.exists() and final.is_dir() and (not pointer.exists() or pointer.read_bytes() != data):
                shutil.rmtree(final)
            raise
