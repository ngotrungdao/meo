"""Reproducible package examples and offline native delivery checks."""
import argparse
import json
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from native_project_tests import MAC, PREBUILT, EXTERN, project_files, published, put

ROOT = Path(__file__).resolve().parents[2]
TOOL = ROOT / "scripts/native_review.py"
WINDOWS = os.name == "nt"


def run(*args, cwd, error=None, env=None):
    author = os.environ.get("MEO_TEST_AUTHOR")
    native = author and len(args) >= 3 and args[:2] == (sys.executable, "-B") and Path(args[2]) == TOOL
    if native:
        args = (author, *args[3:])
        env = dict(os.environ if env is None else env, MEO_BIND_REPORT="1")
    p = subprocess.run(args, cwd=cwd, timeout=120, text=True, capture_output=True, env=env)
    if native:
        if os.environ.get("MEO_TEST_LEDGER") == "probe":
            evidence = re.search(r"(?m)^peak [1-9]\d* final 0\nallocation attempts [1-9]\d*\n\Z", p.stderr)
        else:
            evidence = "meo-bind: live tables=0 children=0 directories=0" in p.stderr
        if not evidence:
            raise RuntimeError(("missing cleanup evidence", args, p.returncode, p.stderr[-500:]))
        marker = os.environ.get("MEO_TEST_SELECTION")
        if marker:
            Path(marker).write_text(author, encoding="utf8")
    if (error is None and p.returncode) or (error is not None and
            (not p.returncode or error not in p.stderr)):
        raise RuntimeError((args, error, p.returncode, p.stdout[-300:], p.stderr[-1000:]))
    return p.stdout.strip()


def example(compiler, root, kind):
    app, pkg = project_files(compiler, root, "prebuilt" if kind == "shared" else kind,
                             True, dict(os.environ))
    if kind == "shared":
        cc = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
        lib = "adder.dll" if WINDOWS else "libadder.dylib" if MAC else "libadder.so"
        if WINDOWS:
            flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                     "--sysroot=" + str(compiler.parent / "mingw"),
                     "--ld-path=" + str(cc.parent / "ld.lld.exe"), "-rtlib=libgcc",
                     "-shared", "-Wl,--out-implib,adder.lib"]
            put(pkg / "provider.c", "__declspec(dllexport) " + (pkg / "provider.c").read_text().splitlines()[-1] + "\n")
        elif MAC:
            flags = ["-dynamiclib", "-install_name", "@loader_path/" + lib]
        else:
            flags = ["-shared", "-fPIC", "-Wl,-soname," + lib]
        run(cc, *flags, "provider.c", "-o", lib, cwd=pkg)
        manifest = pkg / "meo.toml"
        put(manifest, manifest.read_text().replace(PREBUILT, lib))
    return app, pkg


def approve_scalars(tool, report, author):
    """Only for the known scalar fixtures below. Explicitly exclude the other controls."""
    data = json.loads(report.read_bytes())
    functions = {}
    for name in data["discovery"]["requested"] or data["declarations"]:
        if name not in data["declarations"]:
            functions[name] = dict(exclude="discovery control outside this scalar fixture")
            continue
        fn = data["discovery"]["api"][name]
        functions[name] = dict(call=dict(use="local"),
                               result=dict(kind="void" if fn["result"]["spelling"] == "void" else "value"),
                               parameters=[dict(kind="value") for _ in fn["parameters"]])
    choices = author.with_suffix(".input.json")
    put(choices, json.dumps(dict(schema=1, inspection=data["inspection"], functions=functions,
                                rules=dict(local=dict(errors="none", thread="any", blocking="never")))))
    tool("review", report, author, "--decisions", choices)
    return json.loads(author.read_bytes())


def check(compiler, work):
    def tool(*args, error=None):
        return run(sys.executable, "-B", TOOL, "--root", root, "--compiler", compiler,
                   *args, cwd=work, error=error)

    root = work / "isolation"
    root.mkdir()
    run(compiler, "create", "cli", "consumer", cwd=root)
    app = root / "consumer"
    for name, number in [("left", 2), ("right", 7)]:
        pkg = root / name
        (pkg / "src" / name).mkdir(parents=True)
        (pkg / "inc").mkdir()
        put(pkg / "meo.toml", f'[package]\nname="{name}"\nkind="library"\n'
            '[native]\nsource="bridge.h"\nheaders=["api.h"]\ninclude_dirs=["inc"]\n')
        put(pkg / "src" / name / "main.meo", f'module {name};\nextern "C" c_int {name}_call();\n'
            f'public int64 value() {{ unsafe {{ return {name}_call(); }} }}\n')
        put(pkg / "inc/config.h", '#ifndef CONFIG_H\n#define CONFIG_H\n'
            f'#define LOCAL_VALUE {number}\n#endif\n')
        put(pkg / "api.h", f'#include <config.h>\n#if LOCAL_VALUE != {number}\n#error wrong_package\n#endif\n')
        put(pkg / "bridge.h", '#include <config.h>\n'
            f'static int {name}_call(void) {{ return LOCAL_VALUE; }}\n')
    with (app / "meo.toml").open("a") as f:
        f.write('\n[dependencies]\nleft={path="../left"}\nright={path="../right"}\n')
    put(app / "src/consumer/main.meo", 'module consumer;\nimport std.console { print };\n'
        'import left as a;\nimport right as b;\nvoid main() { print(a.value()*10+b.value()); }\n')
    if run(compiler, "run", cwd=app) != "27":
        raise RuntimeError("shared include guard leaked")
    run(compiler, "build", "--debug", cwd=app)
    previous = published(app)
    (pkg / "inc/config.h").rename(pkg / "inc/private.h")
    run(compiler, "build", cwd=app, error="config.h")
    if published(app) != previous:
        raise RuntimeError("missing private include replaced build")
    print("PASS private inline and validation includes, guard isolation and rollback", flush=True)

    root = work / "scalar"
    app, pkg = example(compiler, root, "unit")
    (pkg / "private headers").mkdir()
    put(pkg / "private headers/detail.h", "#if FEATURE != 7\n#error wrong FEATURE\n#endif\n")
    put(pkg / "add.h", """#include <detail.h>
#include <stdint.h>
#include <stddef.h>
int simple_add(int, int);
double scale(double);
_Bool ready(_Bool);
void reset_value(void);
unsigned long rank_value(unsigned short);
uint32_t fixed_value(uint32_t);
size_t count_value(size_t);
float single_value(float);
int unused(void);
int varying(int, ...);
void *opaque(void);
""")
    put(pkg / "add.c", """#include "add.h"
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CGColorSpace.h>
#endif
int simple_add(int a, int b) {
#ifdef __APPLE__
    if (!CFStringGetTypeID() || !CGColorSpaceGetTypeID()) return -1;
#endif
    return a+b;
}
double scale(double x) { return x * 2; }
_Bool ready(_Bool x) { return x; }
void reset_value(void) {}
unsigned long rank_value(unsigned short x) { return x; }
uint32_t fixed_value(uint32_t x) { return x; }
size_t count_value(size_t x) { return x; }
float single_value(float x) { return x; }
""")
    put(pkg / "bridge.h", "#include <detail.h>\n")
    put(pkg / "meo.toml", (pkg / "meo.toml").read_text().split("[native]")[0] +
        '[native]\ninclude_dirs=["private headers"]\ndefines={FEATURE=7}\nsource="bridge.h"\nheaders=["add.h"]\nunits=["add.c","unused.c"]\n'
        '[native.platform.macos]\nframeworks=["CoreFoundation","CoreGraphics"]\n[native.select]\n"add.c"=["simple_add"]\n"unused.c"=["unused"]\n')
    report, author, output = work / "types.json", work / "decisions.json", work / "types.meo"
    put(pkg / "VERSION", "1.0\n")
    tool("inspect", "adder/add.h", report, "--provider-version-file", "adder/VERSION")
    data = json.loads(report.read_bytes())
    if (len(data["declarations"]) != 9 or
            not all(name in str(data["unsupported"]) for name in ("opaque", "varying"))):
        raise RuntimeError((data["declarations"], data["unsupported"]))
    approve_scalars(tool, report, author)
    tool("generate", "adder/add.h", output, "--review", author)
    put(pkg / "src/adder/main.meo", "module adder;\n" + output.read_text() + """
public int64 sum() { unsafe {
    reset_value();
    if (!ready(true) || scale(2.0) != 4.0 || rank_value(3) != 3 ||
        fixed_value(4) != 4 || count_value(5) != 5) { return 0; }
    return simple_add(4, 5);
} }
""")
    side = root / "side"
    (side / "src/side").mkdir(parents=True)
    (side / "inc").mkdir()
    put(side / "inc/detail.h", "#if FEATURE != 8\n#error wrong sibling\n#endif\n")
    put(side / "src/side/main.meo", "module side; public int64 marker() { return 0; }\n")
    put(side / "meo.toml", '[package]\nname="side"\nkind="library"\n[native]\n'
        'source="side.h"\ninclude_dirs=["inc"]\ndefines={FEATURE=8}\nunits=["side.c"]\n')
    put(side / "side.h", "int side_check(void);\n")
    put(side / "side.c", "#include <detail.h>\nint side_check(void) { return FEATURE; }\n")
    with (pkg / "meo.toml").open("a") as f:
        f.write('\n[dependencies]\nside={path="../side"}\n')
    src = pkg / "add.c"
    put(src, "int side_check(void);\n" + src.read_text().replace("return a+b;", "return side_check()==8 ? a+b : 0;"))
    run(compiler, "update", cwd=app)
    pin = work / "conditional.json"
    tool("pin", "addapp", pin)
    contents = json.loads(pin.read_bytes())
    if contents["inputs"]["adder/unused.c"] is not None or len(contents["selection"]) != 2:
        raise RuntimeError(contents["selection"])
    tool("build", "addapp", pin)
    if run(compiler, "run", cwd=app) != "9":
        raise RuntimeError("generated scalar bindings")
    manifest = pkg / "meo.toml"
    valid = manifest.read_bytes().decode("utf8")
    previous = published(app)
    for find, replace, why in [
        ("private headers", "../addapp", "include_dirs"),
        ("private headers", "C:/invalid", "include_dirs"),
        ('"private headers"', '"private headers","private headers"', "include_dirs"),
        ("FEATURE=7", 'FEATURE="-DOTHER"', "defines"),
        ("FEATURE=7", "MEO_RUNTIME_VALIDATE=0", "defines"),
        ("FEATURE=7", "FEATURE=2147483648", "defines"),
        ("CoreFoundation", "-framework Bad", "frameworks"),
        ("CoreFoundation", "../Bad", "frameworks"),
        ("CoreFoundation", "CoreGraphics", "frameworks"),
        *([("CoreGraphics", "MissingMeoFramework", "MissingMeoFramework")] if sys.platform == "darwin" else []),
    ]:
        put(manifest, valid.replace(find, replace))
        run(compiler, "build", cwd=app, error=why)
        if published(app) != previous:
            raise RuntimeError("invalid setting replaced previous output")
    put(manifest, valid)
    put(pkg / "unused.c", "int unused(void) {return 1;}\n")
    tool("verify", "addapp", pin, error="adder/unused.c")
    tool("pin", "addapp", pin)
    put(pkg / "unused.c", "int unused(void) {return 2;}\n")
    tool("build", "addapp", pin, error="adder/unused.c")
    print("PASS generated scalar types and conditional native inventory", flush=True)

    for kind in ("inline", "prebuilt", "mixed", "unit"):
        root = work / kind
        app, pkg = example(compiler, root, kind)
        if run(compiler, "run", cwd=app) != "9":
            raise RuntimeError(kind)
    manifest = pkg / "meo.toml"
    put(pkg / "bridge.h", "/* API supplied by the validation header. */\n")
    put(manifest, manifest.read_text().replace('source="add.h"', 'source="bridge.h"\nheaders=["add.h"]'))
    api = pkg / "add.h"
    (pkg / "detail").mkdir()
    detail = pkg / "detail/add.h"
    put(detail, "#define BONUS 0\n")
    put(api, '#include "detail/add.h"\nint simple_add(int, int);\nvoid *unknown(void);\n')
    put(pkg / "add.c", (pkg / "add.c").read_text().replace("a + b", "a + b + BONUS"))
    report, author, output = work / "report.json", work / "author.json", work / "api.meo"
    put(pkg / "VERSION", "1.0\n")
    tool("inspect", "adder/add.h", report, "--provider-version-file", "adder/VERSION")
    data = json.loads(report.read_bytes())
    if "unknown" not in str(data["unsupported"]) or list(data["declarations"]) != ["simple_add"]:
        raise RuntimeError(data)
    review = approve_scalars(tool, report, author)
    generate = ("generate", "adder/add.h", output, "--review", author)
    tool(*generate)
    first = output.read_bytes()
    tool(*generate)
    if first != output.read_bytes() or b"adder/add.h:2:" not in first:
        raise RuntimeError(first)
    put(author, json.dumps(dict(review, retention="")))
    tool(*generate, error="unknown or conflicting")
    put(author, json.dumps(review))
    original = api.read_text()
    put(api, original + "int another(void);\n")
    tool("inspect", "adder/add.h", report, "--provider-version-file", "adder/VERSION")
    if "another" not in json.loads(report.read_bytes())["declarations"]:
        raise RuntimeError("missing header diff")
    tool(*generate, error="changed")
    put(api, original + "int simple_add(int,int);\n")
    tool(*generate, error="changed")  # Compatible redeclarations still invalidate a prior review.
    if output.read_bytes() != first:
        raise RuntimeError("lost reviewed declarations")
    put(api, original)
    entry = pkg / "src/adder/main.meo"
    put(entry, entry.read_text().replace(EXTERN, output.read_text()))
    run(compiler, "create", "cli", "second", cwd=root)
    other = root / "second"
    with (other / "meo.toml").open("a") as f:
        f.write('\n[dependencies]\nadder={path="../adder"}\n')
    put(other / "src/second/main.meo", (app / "src/addapp/main.meo").read_text().replace("module addapp;", "module second;"))
    leaf = root / "leaf"
    (leaf / "src/leaf").mkdir(parents=True)
    put(leaf / "src/leaf/main.meo", "module leaf; public int64 zero() { return 0; }\n")
    put(leaf / "meo.toml", '[package]\nname="leaf"\nkind="library"\n'
        '[native]\nsource="base.h"\nunits=["add.c"]\n')
    put(leaf / "base.h", "int leaf_zero(void);\n")
    put(leaf / "add.c", "int leaf_zero(void) { return 0; }\n")
    with manifest.open("a") as f:
        f.write('\n[dependencies]\nleaf={path="../leaf"}\n')
    put(pkg / "add.c", "int leaf_zero(void);\n" +
        (pkg / "add.c").read_text().replace(" + BONUS", " + BONUS + leaf_zero()"))
    if run(compiler, "run", cwd=other) != "9":
        raise RuntimeError("second consumer")
    pin = work / "pin.json"
    tool("pin", "second", pin)
    root = root.rename(work / "moved project")
    other, pkg = root / "second", root / "adder"
    run(compiler, "update", cwd=other)
    tool("build", "second", pin)
    leaf_unit = root / "leaf/add.c"
    good = leaf_unit.read_text()
    put(leaf_unit, good + "int simple_add(int x, int y) { return 0; }\n")
    run(compiler, "build", "--locked", cwd=other, error="simple_add")
    put(leaf_unit, good)
    before = published(other)
    detail = pkg / "detail/add.h"
    put(detail, "#define BONUS 1\n")
    tool("build", "second", pin, error="adder/detail/add.h")
    if published(other) != before:
        raise RuntimeError("pin failure changed published build")
    run(compiler, "build", "--locked", cwd=other)
    if run(compiler, "run", cwd=other) != "10":
        raise RuntimeError("editable input")
    put(pkg / "escape.c", '#include "../outside.h"\n')
    put(root / "outside.h", "")
    manifest = pkg / "meo.toml"
    put(manifest, manifest.read_text().replace('["add.c"]', '["escape.c"]'))
    tool("pin", "second", pin, error="outside package")
    print("PASS examples, transitive header drift, relocation, review and two consumers", flush=True)

    root = work / "shared"
    app, pkg = example(compiler, root, "shared")
    lib = next(pkg.glob("adder.dll" if WINDOWS else "libadder.*"))
    run(compiler, "update", cwd=app)
    dest = work / "installation"
    tool("pin", "addapp", pin)
    stage = ("stage", "addapp", pin, dest, "--ship", "adder/" + lib.name)
    tool(*stage)
    current = dest / "current.json"
    saved = current.read_bytes()
    selected = json.loads(saved)
    image = dest / selected["image"]
    exe = image / selected["program"]
    empty = work / "empty"
    empty.mkdir()
    env = {key: value for key, value in os.environ.items()
           if key in ("SystemRoot", "SYSTEMROOT", "WINDIR", "TEMP", "TMP")}
    env["PATH"] = str(empty)
    if sys.platform == "linux":
        env["LD_LIBRARY_PATH"] = str(image)
    if run(exe, cwd=empty, env=env) != "9":
        raise RuntimeError("relocated runtime")
    tool("stage", "addapp", pin, dest, error="explicit --ship")
    tool(*stage, "--ship", "adder/" + lib.name, error="collision")
    hidden = lib.rename(pkg / "unavailable")
    tool(*stage, error=lib.name)
    if saved != current.read_bytes() or run(exe, cwd=empty, env=env) != "9":
        raise RuntimeError("previous installation lost")
    hidden.rename(lib)
    if not WINDOWS:
        # Missing at load time, independently of build-time library checks.
        with tempfile.TemporaryDirectory(dir=work) as missing:
            standalone = Path(missing) / exe.name
            shutil.copy2(exe, standalone)
            run(standalone, cwd=empty, env=dict(env, LD_LIBRARY_PATH=missing), error=lib.name)
    if WINDOWS:
        manifest = pkg / "meo.toml"
        put(manifest, manifest.read_text().replace(lib.name, "adder.lib"))
        run(compiler, "build", cwd=app, error="adder.lib")
    print("PASS clean shared load, missing dependency, staging rollback and collision",
          "tool bytes", TOOL.stat().st_size)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--examples", type=Path)
    args = parser.parse_args()
    binary = args.compiler.resolve(strict=True)
    if args.examples:
        args.examples.mkdir(parents=True, exist_ok=False)
        for kind in ("inline", "unit", "prebuilt", "mixed", "shared"):
            _, package = example(binary, args.examples.resolve() / kind, kind)
            put(package / "VERSION", "1.0\n")
    else:
        with tempfile.TemporaryDirectory(prefix="native delivery ") as folder:
            check(binary, Path(folder).resolve())
