"""Validate the small Phase 9 distribution index without importing providers."""

from pathlib import Path
import argparse
import ast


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
    assert header == {"version": 1, "stdlib_revision": 31}
    sections = [line.strip()[1:-1] for line in index_path.read_text(encoding="utf-8").splitlines()
                if line.strip().startswith("[") and line.strip().endswith("]")]
    assert sections == ["default.string", "native.string"]
    defaults = {"string": read_section(index_path, "default.string")}
    assert defaults == {"string": {"contains": "std.text", "trim": "std.text",
                                  "trimSpace": "std.text"}}
    assert read_section(index_path, "native.string") == {
        "contains": "vo_text_contains", "trim": "vo_text_trim_into",
        "trimSpace": "vo_text_trim_into"}
    for methods in defaults.values():
        for identity in methods.values():
            assert identity.startswith("std.")
            leaf = identity[4:]
            assert leaf and leaf.isidentifier()
            provider = (root / leaf).resolve(strict=True)
            assert provider.parent == root, "provider escapes installed distribution"
            package = read_section(provider / "vo4.toml", "package")
            assert package["name"] == leaf
            assert package["kind"] == "library"
            assert package["stdlib_revision"] == header["stdlib_revision"]
            assert (provider / "src" / leaf).is_dir()
    assert "textcase" not in str(defaults)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--stdlib", type=Path, default=Path(__file__).resolve().parents[2] / "stdlib")
    args = parser.parse_args()
    check(args.stdlib)
    print("default binding index: canonical provider and private scope OK")
