#!/usr/bin/env python3
"""Exercise weak-collection compiler switches in direct and package builds."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import tempfile

from tests.support.test_support import run_command
from tests.support.project import invoke
from tests.language.ownership.factoring import check_lsp


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-weak-switches-") as directory:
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
            "sets.meo": "class Item {} void main() { own Set<weak Item> items = new Set<weak Item>(); }",
            "maps.meo": "class Item {} void main() { own Map<weak Item, int64> items = new Map<weak Item, int64>(); }",
            "embedded.meo": "class Item {} void main() { own Map<weak Item, embed Item> items = new Map<weak Item, embed Item>(); }",
            "generic.meo": "class Item {} class Unused<T : object> { embed Set<weak Item> itemsChild; } void main() {}",
            "genericmap.meo": "class Item {} void unused<T : value>() { own Map<weak Item, int64> items = new Map<weak Item, int64>(); } void main() {}",
            "genericsignatureset.meo": "void unused<T : object>(weak Set<weak T> itemsView) {} void main() {}",
            "genericsignaturemap.meo": "void unused<T : object>(weak Map<weak T, int64> itemsView) {} void main() {}",
        }
        for name, text in fixtures.items():
            write_fixture(Path("direct") / name, text)
        set_error = "weak sets are disabled by compiler option"
        map_error = "weak map keys are disabled by compiler option"
        for name, flag, error in (
            ("sets.meo", "--no-weak-sets", set_error),
            ("maps.meo", "--no-weak-map-keys", map_error),
            ("embedded.meo", "--no-weak-map-keys", map_error),
            ("generic.meo", "--no-weak-sets", set_error),
            ("genericmap.meo", "--no-weak-map-keys", map_error),
            ("genericsignatureset.meo", "--no-weak-sets", set_error),
            ("genericsignaturemap.meo", "--no-weak-map-keys", map_error),
        ):
            expect("direct", ["--emit-c", name, "out.c"], True)
            expect("direct", ["--emit-c", flag, name, "out.c"], False, error)
        expect("direct", ["--emit-c", "--no-weak-map-keys", "sets.meo", "out.c"], True)
        expect("direct", ["--emit-c", "--no-weak-sets", "maps.meo", "out.c"], True)
        expect("direct", ["--emit-c", "--no-weak-sets", "--no-weak-map-keys", "sets.meo", "out.c"], False, set_error)
        expect("direct", ["--emit-c", "--no-weak-sets", "--no-weak-map-keys", "maps.meo", "out.c"], False, map_error)

        write_fixture(Path("project") / "app" / "main.meo",
                      "module app; import std.console { print }; import lib; void main() { print(lib.value()); }")
        write_fixture(Path("project") / "lib" / "main.meo",
                      "module lib; class Item {} class Unused<T : object> { embed Set<weak Item> itemsChild; } public int64 value() { return 1; }")
        app_source = Path("app") / "main.meo"
        expect("project", ["--emit-c", app_source, "out.c"], True)
        expect("project", ["--emit-c", "--no-weak-sets", app_source, "out.c"], False, set_error)

        write_fixture(Path("app") / "meo.toml",
                      "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\nlib = { path = '../lib' }\n")
        write_fixture(Path("app") / "src" / "app" / "main.meo",
                      "module app; import std.console { print }; import lib; void main() { print(lib.value()); }")
        write_fixture(Path("lib") / "meo.toml", "[package]\nname = 'lib'\nkind = 'library'\n")
        write_fixture(Path("lib") / "src" / "lib" / "main.meo",
                      "module lib; class Item {} class Unused<T : object> { embed Map<weak Item, int64> itemsChild; } public int64 value() { return 1; }")
        expect("app", ["build"], True)
        expect("app", ["build", "--no-weak-sets"], True)
        expect("app", ["build", "--no-weak-map-keys"], False, map_error)
        expect("app", ["build", "--no-weak-sets", "--no-weak-map-keys"], False, map_error)
        invoke(root, compiler, 'create', 'cli', 'toggle')
        app = root / 'toggle'
        source = app / 'src/toggle/main.meo'
        for declaration, flag, error in (
                ('class Item {} void main(){own Set<weak Item> items=new Set<weak Item>();print(1);}',
                 '--no-weak-sets', set_error),
                ('class Item {} void main(){own Map<weak Item,int64> items=new Map<weak Item,int64>();print(1);}',
                 '--no-weak-map-keys', map_error),
                ('void unused<T : object>(weak Set<weak T> itemsView){} void main(){print(1);}',
                 '--no-weak-sets', set_error),
                ('void unused<T : object>(weak Map<weak T,int64> itemsView){} void main(){print(1);}',
                 '--no-weak-map-keys', map_error)):
            program = 'module toggle; import std.console {print}; ' + declaration
            source.write_text(program, encoding='utf8')
            invoke(app, compiler, 'check')
            check_lsp(compiler, app, source, program)
            invoke(app, compiler, 'build')
            invoke(app, compiler, 'build', '--debug')
            assert invoke(app, compiler, 'run').stdout.strip() == '1'
            saved = {p: p.read_bytes() for p in (app / 'build').rglob('*') if p.is_file()}
            for args in [('build', flag), ('build', '--debug', flag)]:
                failed = invoke(app, compiler, *args, status=1)
                assert error in failed.stderr, failed
                assert all(p.read_bytes() == data for p, data in saved.items())
            assert invoke(app, compiler, 'run').stdout.strip() == '1'
        print('PASS created-project weak collection options, default LSP, profiles and rollback')
        print("PASS weak collection switches")


if __name__ == "__main__":
    main()
