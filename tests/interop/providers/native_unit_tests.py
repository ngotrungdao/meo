"""Exercise independent C definitions through an ordinary Meo application."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import json
import os
import platform
import subprocess
import sys
import tempfile

from tests.interop.projects.native_project_tests import digest, published, put


MANIFEST = """
[native]
source = "api.h"
units = ["unit.c"]
"""
HEADER = "int unit_value(int);\n"
VALID = "int unit_value(int x) { return x + 5; }\n"
INVALID = "double unit_value(double x) { return x + 5.0; }\n"
APP = """module unitapp;
import std.console { print };
extern "C" c_int unit_value(c_int xValue);
public int64 answer() { unsafe { return unit_value(4); } }
void main() { print(answer()); }
"""
TEST = """module unitapp_test;
import unitapp { answer };
public bool test_value() { return answer() == 9; }
"""


def exercise(compiler, work, env, baseline=False):
    """Only build the incompatible inputs, even when testing a broken compiler."""
    app = work / "unitapp"
    exe = "unitapp" + compiler.suffix
    log = []

    def command(label, *args, reject=(), cwd=app):
        result = subprocess.run([compiler, *args], cwd=cwd, env=env, capture_output=True,
                                text=True, encoding="utf8", timeout=120)
        log.append(dict(case=label, args=args, status=result.returncode,
                        stdout=result.stdout.strip().replace(str(work), "<root>"),
                        stderr=result.stderr.strip().replace(str(work), "<root>")))
        if result.returncode != int(bool(reject)) or any(s not in result.stderr for s in reject):
            raise RuntimeError((label, reject, result))
        return result.stdout.strip()

    def reject_build(label, *diagnostics, debug=False):
        saved = published(app)
        command(label, "build", *(["--debug"] if debug else []), reject=diagnostics)
        if published(app) != saved:
            raise RuntimeError(f"{label} changed published outputs")

    command("create", "create", "cli", "unitapp", cwd=work)
    source = app / "src/unitapp/main.meo"
    manifest = app / "meo.toml"
    base = manifest.read_text(encoding="utf8")
    unit = app / "unit.c"
    put(manifest, base + MANIFEST)
    put(source, APP)
    put(app / "api.h", HEADER)
    if baseline:
        put(unit, INVALID)
        command("omitted include", "build")
        log[-1]["published_sha256"] = published(app)[exe]
        put(unit, '#include "api.h"\n' + INVALID)
        reject_build("explicit include", "unit.c:2:", "conflicting types", "unit_value", "api.h:1:")
        return log

    # The same package plan serves release, debug, run and the test runner.
    put(unit, VALID)
    (app / "src/unitapp_test").mkdir()
    put(app / "src/unitapp_test/test.meo", TEST)
    command("release", "build")
    command("debug", "build", "--debug")
    if "PASS unitapp_test::test_value" not in command("test", "test"):
        raise RuntimeError(log[-1])
    outputs = published(app)
    if not {exe, "debug/" + exe, "debug/unitapp.meodbg.json",
            "__meo_test_unitapp_test" + compiler.suffix} <= outputs.keys():
        raise RuntimeError(outputs)
    put(unit, INVALID)
    command("semantic analysis", "check")
    reject_build("omitted include", "unit.c:1:", "conflicting types", "unit_value", "main.meo:3:18")
    reject_build("omitted include debug", "unit.c:1:", "conflicting types", "unit_value", debug=True)
    put(unit, '#include "api.h"\n' + INVALID)
    reject_build("explicit include", "unit.c:", "conflicting types", "unit_value")
    put(unit, VALID)
    put(app / "api.h", "double unit_value(double);\n")
    reject_build("incompatible source declaration", "unit_value", "conflicting types")
    put(app / "api.h", HEADER)

    # C treats compatible typedefs and top-level parameter const as equivalent.
    put(unit, "typedef int Number;\nNumber unit_value(const Number x) { return x + 5; }\n")
    if command("compatible typedef", "run") != "9":
        raise RuntimeError(log[-1])
    put(unit, "typedef double Number;\nint unit_value(Number x) { return (int)x; }\n")
    reject_build("incompatible typedef", "unit.c:", "conflicting types", "unit_value")
    put(unit, "int unrelated(void) { return 1; }\n")
    reject_build("missing definition", "unit_value")
    put(unit, "int unit_value = 1;\n")
    reject_build("object instead of function", "unit.c:", "unit_value")
    convention = ("preserve_most" if platform.machine().lower() in ("arm64", "aarch64") else
                  "sysv_abi" if os.name == "nt" else "ms_abi")
    put(unit, f"__attribute__(({convention})) " + VALID)
    reject_build("calling convention", "unit.c:", "unit_value", "calling convention")

    put(source, APP.replace("c_int xValue", "cstring xValue").replace("unit_value(4)", 'unit_value("9")'))
    put(app / "api.h", "int unit_value(const char *);\n")
    put(unit, "int unit_value(const char *x) { return *x - '0'; }\n")
    if command("const input", "run") != "9":
        raise RuntimeError(log[-1])
    put(unit, "int unit_value(char *x) { return *x - '0'; }\n")
    reject_build("discarded const", "unit.c:", "conflicting types", "unit_value")

    # The third file is intentionally invalid. It must be ignored until selected.
    put(source, APP.replace("public int64", 'extern "C" c_int dormant();\npublic int64'))
    put(app / "api.h", HEADER + "int dormant(void);\n")
    put(app / "dormant.c", "#error unexpected dormant unit\n")
    selected = base + """
[native]
sources = ["api.h"]
units = ["unit.c", "peer.c", "dormant.c"]
[native.select]
"dormant.c" = ["dormant"]
"""
    put(manifest, selected)
    put(unit, "static int local(void) { return 2; }\nint peer(void);\n"
              "int unit_value(int x) { return x + local() + peer(); }\n")
    peer = app / "peer.c"
    other = "static int local(void) { return 3; }\nint peer(void) { return local(); }\n"
    put(peer, other)
    if command("private helpers and unused unit", "run") != "9":
        raise RuntimeError(log[-1])
    put(peer, other + VALID)
    reject_build("duplicate definition", "unit_value", "api.h", "unit.c", "peer.c")
    put(peer, other)
    put(manifest, selected.replace('["dormant"]', '["unit_value"]'))
    reject_build("selected unit", "dormant.c:1:", "unexpected dormant unit")

    put(manifest, base + MANIFEST)
    put(source, APP)
    # An inline static binding can call an unrelated helper in another unit.
    # Its private definitions must stay local to the generated translation unit.
    put(app / "api.h", "int helper(void);\nstatic int local(void) { return 2; }\n"
                       "static int unit_value(int x) { return x + local() + helper(); }\n")
    put(unit, "static int local(void) { return 3; }\nint helper(void) { return local(); }\n")
    if command("inline wrapper with independent helper", "run") != "9":
        raise RuntimeError(log[-1])
    put(app / "api.h", HEADER)
    put(unit, '#include "api.h"\n' + VALID)
    if command("repair", "run") != "9":
        raise RuntimeError(log[-1])
    # A transitive C provider must not satisfy the application's import.
    dep = work / "other"
    (dep / "src/other").mkdir(parents=True)
    put(dep / "src/other/main.meo", "module other; public int64 unused() { return 0; }\n")
    put(dep / "meo.toml", '[package]\nname="other"\nkind="library"\n'
        '[native]\nsource="other.h"\nunits=["other.c"]\n')
    put(dep / "other.h", "/* C dependency */\n")
    foreign = dep / "other.c"
    put(foreign, "static double unit_value(double x) { return x; }\n"
                 "int helper(void) { return (int)unit_value(5); }\n")
    put(manifest, base + '\n[dependencies]\nother={path="../other"}\n' + MANIFEST)
    put(unit, "int helper(void); int unit_value(int x) { return x + helper(); }\n")
    command("add dependency", "update")
    if command("private namesake", "run") != "9":
        raise RuntimeError(log[-1])
    put(unit, "int unrelated(void) { return 1; }\n")
    for label, body in [("wrong type", INVALID), ("same type", VALID),
                        ("macro", "#define NAME unit_value\n" + INVALID.replace("unit_value", "NAME")),
                        ("data", "int unit_value = 1;\n")]:
        put(foreign, body)
        reject_build("foreign " + label, "unit_value", "other.c", "unit.c", "main.meo:")
    put(manifest, base + MANIFEST)
    command("remove dependency", "update")
    put(unit, VALID)
    put(manifest, '[package]\nname="unitapp"\nkind="library"\n' + MANIFEST)
    put(source, 'module unitapp;\nextern "C" c_int unit_value(c_int xValue);\n'
                'export "C" int64 answer() { unsafe { return unit_value(4); } }\n')
    command("library lock", "update")
    command("library", "build")
    if not any(p.endswith((".dll", ".so", ".dylib")) for p in published(app)):
        raise RuntimeError(log[-1])
    put(unit, INVALID)
    reject_build("library mismatch", "unit.c:1:", "conflicting types", "unit_value")
    put(unit, "int unrelated(void) { return 0; }\n")
    reject_build("missing library definition", "unit_value", "unit.c")
    return log


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--baseline", action="store_true", help="require the original 14.1 mismatch")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    env = dict(os.environ)
    if (compiler.parent / "llvm").is_dir():
        env.pop("MEO_CLANG", None)
    with tempfile.TemporaryDirectory(prefix="meo unit ") as directory:
        commands = exercise(compiler, Path(directory).resolve(), env, args.baseline)
    if args.report:
        report = dict(platform=sys.platform, compiler=digest(compiler),
                      baseline=args.baseline, commands=commands)
        args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
    print("PASS", "14.1 mismatch reproduction" if args.baseline else
          "independent unit definitions, selection, release/debug/test/library and rollback")


if __name__ == "__main__":
    main()
