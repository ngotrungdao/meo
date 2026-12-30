"""Phase 30.10. Checked enum conversions and explicit weak removal."""
import argparse
from pathlib import Path
import re
import tempfile

from phase28c import invoke
from phase29 import audit_allocations, audit_compiler_cleanup

VALID = Path(__file__).resolve().parents[1] / "fixtures/phase30_10.meo"
PROJECT = VALID.read_text(encoding="utf-8")
EXPECTED = "range\nnegative\nbits\nmember\ndone"


def invalid():
    for statement, error in (
        ("List<weak Item> s_items = new List<weak Item>(); s_items[0] = null;", "removeAt(index)"),
        ("List<weak Item> s_items = new List<weak Item>(); s_items.replaceAt(0, null);", "removeAt(index)"),
        ('Map<string, weak Item> s_map = new Map<string, weak Item>(); s_map["key"] = null;', "remove(key)"),
        ("Map<weak Item, weak Item> s_map = new Map<weak Item, weak Item>(); "
         "Item s_key = new Item(); s_map[s_key] = null;", "remove(key)"),
        ("Bits v_n = Bits.fromUInt64();", "one positional uint64"),
        ("Bits v_n = Bits.fromUInt64(1, 2);", "one positional uint64"),
        ("int64 v_n = 1; Bits v_bad = Bits.fromUInt64(v_n);", "expected uint64"),
        ("uint64 v_n = Bits.A.toUInt64(1);", "takes no arguments"),
        ("int64 v_n = Bits.A.tryToInt64();", "expected non-null"),
    ):
        yield "class Item {} flags Bits : uint64 { A }\nvoid main() { " + statement + " }", error
    yield "enum E { A uint64 toUInt64() { return 1; } } void main() {}", "conflicts with a built-in"
    yield "enum E { tryFromUInt64 } void main() {}", "conflicts with a built-in"


def project(root, c):
    invoke(root, c, "create", "cli", "widths")
    app = root / "widths"
    src = app / "src/widths/main.meo"
    exe = app / "build" / ("widths" + c.suffix)
    prefix = "module widths;\n"
    src.write_text(prefix + PROJECT, encoding="utf-8")
    invoke(app, c, "check")
    invoke(app, c, "build")
    invoke(app, c, "build", "--debug")
    for args in [(exe.parent / "debug" / exe.name,), (c, "run")]:
        p = invoke(app, *args)
        if p.stdout.strip() != EXPECTED:
            raise RuntimeError(p)
    saved = exe.read_bytes()
    for i, (program, message) in enumerate(invalid(), 1):
        src.write_text(prefix + program, encoding="utf-8")
        for command in ("check", "build"):
            try:
                p = invoke(app, c, command, status=1)
            except RuntimeError as exc:
                raise RuntimeError((i, command, program)) from exc
            if (message not in p.stderr or not re.search(r"main\.meo:\d+:", p.stderr) or
                    "input.c:" in p.stderr or exe.read_bytes() != saved):
                raise RuntimeError((i, program, p))
    if invoke(app, exe).stdout.strip() != EXPECTED:
        raise RuntimeError("failed builds corrupted the last good executable")
    expired = VALID.with_name("weak_replacement_map.meo").read_text(encoding="utf-8")
    src.write_text(prefix + expired, encoding="utf-8")
    invoke(app, c, "check")
    invoke(app, c, "build")
    failure = invoke(app, exe, status=1)
    if "null or expired weak reference" not in failure.stderr:
        raise RuntimeError(failure)
    print("PASS enum conversions, explicit removal and rollback", i, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--only", choices=["project", "allocations"])
    args = parser.parse_args()
    c = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        if args.only != "allocations":
            project(root, c)
        if args.only != "project":
            audit_allocations(root, c, VALID, EXPECTED)
            bad = []
            for i, (program, _) in enumerate(invalid()):
                path = root / f"reject{i}.meo"
                path.write_text(program, encoding="utf-8")
                bad.append(path)
            audit_compiler_cleanup(root, c, VALID, *bad)
