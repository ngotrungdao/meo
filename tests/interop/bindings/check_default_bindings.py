"""Validate the small Phase 9 distribution index without importing providers."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import ast
import re
import sys

if not __package__:
    sys.path.append(str(TESTS.parent))
from scripts.distribution import stdlib_revision


def read_section(path: Path, section: str) -> dict[str, object]:
    lines = path.read_text(encoding="utf-8").splitlines()
    active = section == ""
    values = {}
    for line in lines:
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        if line.startswith("[") and line.endswith("]"):
            active = line[1:-1] == section
            continue
        if active:
            key, separator, value = line.partition("=")
            assert separator, f"invalid index entry: {line}"
            key = key.strip()
            assert key and key not in values
            values[key] = ast.literal_eval(value.strip())
    return values


def check(root: Path) -> None:
    root = root.resolve(strict=True)
    index_path = root / "default-bindings.toml"
    header = read_section(index_path, "")
    assert header == {"version": 1, "stdlib_revision": stdlib_revision(TESTS.parent)}
    catalog = root / "providers.toml"
    metadata = read_section(catalog, "")
    assert metadata == {**header, "defaults": "text", "conversions": "native"}
    providers = read_section(catalog, "providers")
    assert "textcase" not in providers
    for name in ("filesystem", "native", "console", "process", "net", "text", "bytes", "builder", "order", "paths", "hash", "json", "toml", "zip",
                 "math", "time", "random", "encoding", "format", "testing", "cli", "log", "io", "address", "http", "tls", "regex"):
        assert providers[name] == {"filesystem": "filesystem", "process": "process", "paths": "filesystem"}.get(name, "all")
    sections = [line.strip()[1:-1] for line in index_path.read_text(encoding="utf-8").splitlines()
                if line.strip().startswith("[") and line.strip().endswith("]")]
    assert sections == ["default.string", "source.string", "append", "template", "string_list"]
    append = read_section(index_path, "append")
    assert set(append) == set("int8 int16 int32 int64 uint8 uint16 uint32 uint64 float32 float64 bool char4".split())
    ops = read_section(index_path, "template")
    assert set(ops) == {"start", "literal", "text", "null", "finish"}
    lists = read_section(index_path, "string_list")
    assert set(lists) == {"join"}
    private = {}
    for role, identity in {**append, **ops, **lists}.items():
        assert re.fullmatch(r"std\.text\.[a-zA-Z_]\w*", identity)
        private.setdefault(identity.split(".")[-1], set()).add(role)
    folder = root / "text/src/text"
    for stem, roles in private.items():
        unit = (folder / (stem + ".meo")).read_text(encoding="utf-8")
        module, *parts = re.split(r"// meo:binding (\w+)[ \t]*\n", unit)
        assert module.strip() == "module text;" and sorted(parts[::2]) == sorted(roles), stem
        for role, declaration in zip(parts[::2], parts[1::2]):
            if role in append:
                parameter = role + r" [^\W\d]\w*"
            elif role in lists:
                parameter = r"uint64 [^\W\d]\w*, c_in string [^\W\d]\w*"
            else:
                parameter = r"c_in string [^\W\d]\w*" if role in ("literal", "text") else ""
            assert re.fullmatch(r'\s*extern "C" atomic_safe c_out string \w+\(' +
                                parameter + r'\);\s*', declaration), role
    defaults = {"string": read_section(index_path, "default.string")}
    methods = set(defaults["string"])
    assert len(methods) == 45
    assert not any(name.startswith("tryParse") for name in methods)
    assert {"contains", "trim", "trimSpace"} <= methods
    assert defaults == {"string": {name: "std.text" for name in methods}}
    sources = read_section(index_path, "source.string")
    assert set(sources) == methods
    assert set(sources.values()).isdisjoint(private)
    assert {path.stem for path in folder.glob("*.meo")} == (
        {"api", "text", "tokens"} | set(sources.values()) | set(private))
    assert all(stem.isascii() and stem.isidentifier() for stem in sources.values())
    for name in methods:
        assert (root / "text/src/text" / (sources.get(name, name) + ".meo")).is_file()
    direct = {"count", "contains", "containsAny", "containsRune", "startsWith", "endsWith",
              "indexOf", "lastIndexOf", "compare", "codePointCount"}
    direct.update({"trim", "trimSpace", "slice", "trimPrefix", "trimSuffix", "trimChars",
                   "trimLeft", "trimRight", "replace", "replaceAll", "repeat"})
    direct.update("parse" + suffix
                  for suffix in ("Int8", "Int16", "Int32", "Int64", "UInt8", "UInt16", "UInt32",
                                 "UInt64", "Float32", "Float64", "Bool", "Char4"))
    direct.update({"toLower", "toUpper", "toTitle", "toLowerLocale", "toUpperLocale",
                   "toTitleWords", "toTitleWordsLocale", "equalFold",
                   "normalizeNFC", "normalizeNFD", "normalizeNFKC", "normalizeNFKD"})
    assert methods == direct
    circular = set()
    for name in methods:
        source = (root / "text/src/text" / (sources.get(name, name) + ".meo")).read_text(encoding="utf-8")
        declaration = re.search(r"\bpublic\s+\w+\??\s+" + re.escape(name) +
                                r"\(\s*string\s+(\w+)", source)
        assert declaration, name
        if re.search(r"\b" + re.escape(declaration[1]) + r"\s*\.\s*" + re.escape(name) + r"\s*\(", source):
            circular.add(name)
    assert not circular, circular
    for methods in defaults.values():
        for identity in methods.values():
            assert identity.startswith("std.")
            leaf = identity[4:]
            assert leaf and leaf.isidentifier()
            provider = (root / leaf).resolve(strict=True)
            assert provider.parent == root, "provider escapes installed distribution"
            package = read_section(provider / "meo.toml", "package")
            assert package["name"] == leaf
            assert package["kind"] == "library"
            assert package["stdlib_revision"] == header["stdlib_revision"]
            assert (provider / "src" / leaf).is_dir()
    assert "textcase" not in str(defaults)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--stdlib", type=Path, default=TESTS.parent / "stdlib")
    args = parser.parse_args()
    check(args.stdlib)
    print("default binding index: canonical provider and private scope OK")
