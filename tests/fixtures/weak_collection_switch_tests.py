#!/usr/bin/env python3
"""Exercise weak-collection compiler switches in direct and package builds."""

import argparse
from pathlib import Path
import tempfile

from test_support import run_command


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve()
    with tempfile.TemporaryDirectory(prefix="vo4-weak-switches-") as directory:
        root = Path(directory)

        def write_fixture(relative, text):
            path = root / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")

        def expect(directory, arguments, success, message=""):
            status, text = run_command([compiler, *arguments], root / directory)
            if (status == 0) != success or (message and message not in text):
                raise RuntimeError(f"Unexpected compiler result {status}: {text}")

        fixtures = {
            "sets.vo4": "class Item {} void main() { Set<weak Item> s_items = new Set<weak Item>(); }",
            "maps.vo4": "class Item {} void main() { Map<weak Item, int64> s_items = new Map<weak Item, int64>(); }",
            "embedded.vo4": "class Item {} void main() { Map<weak Item, embed Item> s_items = new Map<weak Item, embed Item>(); }",
            "generic.vo4": "class Item {} class Unused<T : object> { Set<weak Item> e_items; } void main() {}",
            "genericmap.vo4": "class Item {} void unused<T : value>() { Map<weak Item, int64> s_items = new Map<weak Item, int64>(); } void main() {}",
            "genericsignatureset.vo4": "void unused<T : object>(Set<weak T> w_items) {} void main() {}",
            "genericsignaturemap.vo4": "void unused<T : object>(Map<weak T, int64> w_items) {} void main() {}",
        }
        for name, text in fixtures.items():
            write_fixture(Path("direct") / name, text)
        set_error = "weak sets are disabled by compiler option"
        map_error = "weak map keys are disabled by compiler option"
        for name, flag, error in (
            ("sets.vo4", "--no-weak-sets", set_error),
            ("maps.vo4", "--no-weak-map-keys", map_error),
            ("embedded.vo4", "--no-weak-map-keys", map_error),
            ("generic.vo4", "--no-weak-sets", set_error),
            ("genericmap.vo4", "--no-weak-map-keys", map_error),
            ("genericsignatureset.vo4", "--no-weak-sets", set_error),
            ("genericsignaturemap.vo4", "--no-weak-map-keys", map_error),
        ):
            expect("direct", ["--emit-c", name, "out.c"], True)
            expect("direct", ["--emit-c", flag, name, "out.c"], False, error)
        expect("direct", ["--emit-c", "--no-weak-map-keys", "sets.vo4", "out.c"], True)
        expect("direct", ["--emit-c", "--no-weak-sets", "maps.vo4", "out.c"], True)
        expect("direct", ["--emit-c", "--no-weak-sets", "--no-weak-map-keys", "sets.vo4", "out.c"], False, set_error)
        expect("direct", ["--emit-c", "--no-weak-sets", "--no-weak-map-keys", "maps.vo4", "out.c"], False, map_error)

        write_fixture(Path("project") / "app" / "main.vo4",
                      "module app; import std.console { print }; import lib; void main() { print(lib.value()); }")
        write_fixture(Path("project") / "lib" / "main.vo4",
                      "module lib; class Item {} class Unused<T : object> { Set<weak Item> e_items; } public int64 value() { return 1; }")
        app_source = Path("app") / "main.vo4"
        expect("project", ["--emit-c", app_source, "out.c"], True)
        expect("project", ["--emit-c", "--no-weak-sets", app_source, "out.c"], False, set_error)

        write_fixture(Path("app") / "vo4.toml",
                      "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\nlib = { path = '../lib' }\n")
        write_fixture(Path("app") / "src" / "app" / "main.vo4",
                      "module app; import std.console { print }; import lib; void main() { print(lib.value()); }")
        write_fixture(Path("lib") / "vo4.toml", "[package]\nname = 'lib'\nkind = 'library'\n")
        write_fixture(Path("lib") / "src" / "lib" / "main.vo4",
                      "module lib; class Item {} class Unused<T : object> { Map<weak Item, int64> e_items; } public int64 value() { return 1; }")
        expect("app", ["build"], True)
        expect("app", ["build", "--no-weak-sets"], True)
        expect("app", ["build", "--no-weak-map-keys"], False, map_error)
        expect("app", ["build", "--no-weak-sets", "--no-weak-map-keys"], False, map_error)
        print("PASS weak collection switches")


if __name__ == "__main__":
    main()
