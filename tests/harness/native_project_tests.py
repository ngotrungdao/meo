"""Created-project regression matrix for native analysis and installed Clang."""
import argparse
import hashlib
import json
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

from native_analysis_tests import _snapshot, open_diagnostics, verify_analysis

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "fixtures"))
from test_support import indexed_archive

PROTOTYPE = "int simple_add(int, int);\n"
DEFINITION = "int simple_add(int a, int b) { return a + b; }\n"
EXTERN = 'extern "C" c_int simple_add(c_int v_a, c_int v_b);\n'
OLD_ERROR = "external functions are not supported in package builds"
MAC = sys.platform == "darwin"
PREBUILT = "provider.dylib" if MAC else "provider.a"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def put(path, source):
    path.write_bytes(source.encode())


def make_provider(compiler, directory, env, prototype=PROTOTYPE, definition=DEFINITION):
    # No external archiver. This fixture exports just one known symbol, on
    # both COFF and ELF. The Darwin application driver uses a deferred dylib.
    cc = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
    if os.name != "nt" and not (compiler.parent / "llvm").exists():
        cc = Path(env.get("MEO_CLANG", "/usr/bin/clang"))
    put(directory / "add.h", prototype)
    put(directory / "provider.c", '#include "add.h"\n' + definition)
    switches = (["--no-default-config", "--target=x86_64-w64-windows-gnu",
                 "--sysroot=" + str(compiler.parent / "mingw")] if os.name == "nt" else ["-fPIC"])
    # A relative install name would look in the app's working directory
    # even for a sibling dependency. Keep the ID local to this fixture.
    mode = (["-dynamiclib", "-install_name", str(directory / PREBUILT), "-o", PREBUILT]
            if MAC else ["-c", "-o", "add.o"])
    subprocess.run([cc, *switches, "provider.c", *mode], cwd=directory, env=env,
                   check=True, timeout=60, capture_output=True)
    if not MAC:
        obj = (directory / "add.o").read_bytes()
        (directory / PREBUILT).write_bytes(indexed_archive([obj], [(b"simple_add", 0)]))


def project_files(compiler, root, kind, dep, env):
    root.mkdir()
    subprocess.run([compiler, "create", "cli", "addapp"], cwd=root, env=env,
                   check=True, capture_output=True, timeout=30)
    app = root / "addapp"
    provider = root / "adder" if dep else app
    source = app / "src/addapp/main.meo"
    start = 'module addapp;\nimport std.console { print };\n'
    if dep:
        (provider / "src/adder").mkdir(parents=True)
        put(provider / "meo.toml", '[package]\nname="adder"\nkind="library"\n')
        with (app / "meo.toml").open("a") as out:
            out.write('\n[dependencies]\nadder={path="../adder"}\n')
        put(source, start + 'import adder as a;\nvoid main() { print(a.sum()); }\n')
        source = provider / "src/adder/main.meo"
        start = "module adder;\n"
    native = "[native]\n"
    decl = EXTERN
    call = "simple_add(4, 5)"
    if kind == "inline":
        put(provider / "inline.h", "static " + DEFINITION)
        native += 'source="inline.h"\n'
    elif kind == "unit":
        put(provider / "add.h", PROTOTYPE)
        put(provider / "add.c", '#include "add.h"\n' + DEFINITION)
        native += 'source="add.h"\nunits=["add.c"]\n'
    else:
        make_provider(compiler, provider, env)
        if kind == "mixed":
            put(provider / "extra.h", "static int local_zero(void) { return 0; }\n")
            native += 'source="extra.h"\nlinked_symbols=["simple_add"]\n'
            decl += 'extern "C" c_int local_zero();\n'
            call += " + local_zero()"
        native += f'headers=["add.h"]\nlibraries=["{PREBUILT}"]\n'
    with (provider / "meo.toml").open("a") as out:
        out.write("\n" + native)
    entry = ("public int64 sum() { unsafe { return " + call + "; } }\n" if dep else
             "void main() { unsafe { print(" + call + "); } }\n")
    put(source, start + decl + entry)
    return app, provider


def published(app):
    folder = app / "build"
    return {p.relative_to(folder).as_posix(): digest(p) for p in folder.rglob("*") if p.is_file()}


def adapter_inputs(stderr):
    """Read the driver's failure trace, not the list of available files."""
    return {kind: Path(name).name for kind, name in re.findall(
        r"^  (source|unit|header|library)(?: [0-9]+)?: (.+)$", stderr, re.MULTILINE)}


def adapter_case(compiler, root, env, case, declaration, expression, historical):
    app, provider = project_files(compiler, root, "prebuilt", True, env)
    output = app / "build" / ("addapp" + compiler.suffix)
    missing = case == "bridge-only"
    succeeds = not missing and (not historical or case == "control")
    message = "native.linked_symbols entry 'simple_add' is not an external function in module 'adder'"
    if not succeeds:
        # Publish a working prebuilt-only application before a rejection.
        subprocess.run([compiler, "build"], cwd=app, env=env, check=True, capture_output=True, timeout=120)
        if not output.is_file():
            raise RuntimeError("no previous executable")
    before = published(app)
    put(provider / "meo.toml", '[package]\nname="adder"\nkind="library"\n[native]\n'
        'source="bridge.h"\nunits=["bridge.c"]\nheaders=["add.h"]\n'
        f'libraries=["{PREBUILT}"]\nlinked_symbols=["simple_add"]\n')
    put(provider / "bridge.h", "int bridge_sum(int,int);\n")
    unit = provider / "bridge.c"
    body = '#include "add.h"\nint bridge_sum(int a, int b) { return simple_add(a,b); }\n'
    put(unit, body)
    put(provider / "src/adder/main.meo", "module adder;\n" + declaration +
        'extern "C" c_int bridge_sum(c_int v_a, c_int v_b);\n'
        "public int64 sum() { unsafe { return " + expression + "; } }\n")
    record = dict(case=case, expression=expression, declares_simple_add=bool(declaration),
                  provider_sha256=digest(provider / PREBUILT), before=before)

    def invoke(command, reject=False, trace=False):
        start = time.monotonic()
        result = subprocess.run([compiler, command], cwd=app, capture_output=True, timeout=120,
                                text=True, encoding="utf8",
                                env=dict(env, MEO_TRACE_NATIVE_BYTES="1") if trace else env)
        elapsed = round((time.monotonic() - start) * 1000, 2)
        errors = [line for line in result.stderr.splitlines()
                  if not (MAC and line.endswith(": replacing existing signature"))]
        if trace:
            if len(errors) != 1 or not re.fullmatch(r"MEO generated C bytes: [1-9][0-9]*", errors[0]):
                raise RuntimeError(result)
            record.update(generated_c_bytes=int(errors.pop().split()[-1]), clean_build_ms=elapsed)
        if (result.returncode != int(reject) or bool(errors) != reject or
                (reject and result.stdout) or (command == "check" and result.stdout) or
                (reject and command != "check" and "previous executable preserved" not in result.stderr)):
            raise RuntimeError(result)
        first = errors[0] if errors else None
        if first:
            first = first.replace("\\", "/").replace(root.as_posix() + "/", "")
            if missing and not first.endswith("main.meo:3: " + message):
                raise RuntimeError(result)
            if case == "unused-extern":
                if MAC and "undefined symbols" in first.lower() and len(errors) > 1:
                    first += " " + errors[1].strip()
                if not re.search(r"undefined (symbol|reference).*simple_add", first, re.I):
                    raise RuntimeError(result)
        record[command] = dict(status=result.returncode, first_error=first,
                               stdout=result.stdout.strip().replace(str(root), "<root>").replace("\\", "/"))
        return result.stderr

    snapshot = _snapshot(root)
    invoke("check", reject=missing)
    diagnostics = open_diagnostics(compiler, app, env)
    if (([d["message"] for d in diagnostics] != ([message] if missing else [])) or
            (missing and diagnostics[0]["range"]["start"] != {"line": 2, "character": 7}) or
            _snapshot(root) != snapshot):
        raise RuntimeError(("unexpected analysis result or modified project", diagnostics))
    record["lsp"] = diagnostics
    error = invoke("build", reject=not succeeds, trace=succeeds)
    record["after_build"] = published(app)
    run_error = invoke("run", reject=not succeeds)
    record["after_run"] = published(app)
    selected = {} if missing else dict(source="bridge.h", unit="bridge.c")
    if succeeds:
        if record["run"]["stdout"] != "9" or not output.is_file():
            raise RuntimeError(record)
        record["executable_bytes"] = output.stat().st_size
        # The driver only prints selected paths on failure. Let the unit
        # finish import discovery before rejecting the inline adapter.
        rejected = unit if historical else provider / "bridge.h"
        original = rejected.read_bytes()
        rejected.write_bytes(b'#error adapter selection probe\n' + original)
        try:
            probe = subprocess.run([compiler, "build"], cwd=app, env=env, capture_output=True,
                                   text=True, encoding="utf8", timeout=120)
            if (probe.returncode != 1 or "adapter selection probe" not in probe.stderr
                    or published(app) != record["after_run"]):
                raise RuntimeError(probe)
            error = probe.stderr
        finally:
            rejected.write_bytes(original)
        selected.update(header="add.h", library=PREBUILT)
    elif (before != record["after_build"] or before != record["after_run"] or
          adapter_inputs(error) != adapter_inputs(run_error)):
        raise RuntimeError(record)
    record["selection_observed_at"] = ("post-run unit rejection" if historical else
                                      "post-run adapter rejection") if succeeds else "build and run"
    record["selected_inputs"] = adapter_inputs(error)
    if record["selected_inputs"] != selected:
        raise RuntimeError((selected, error))
    return record


def adapter_rejections(compiler, root, env):
    """Exercise the C-only caller, including providers the system linker might silently accept."""
    app, provider = root / "addapp", root / "adder"
    staging = root / "staging"
    staging.mkdir()
    env = dict(env, TMP=str(staging), TEMP=str(staging), TMPDIR=str(staging))
    manifest = provider / "meo.toml"
    base = manifest.read_text(encoding="utf8")
    second = provider / "second"
    second.mkdir()
    # The duplicate must have both a distinct file identity and a distinct
    # Mach-O install name so it reaches the ambiguous symbol check.
    make_provider(compiler, second, env)
    both = base.replace(f'["{PREBUILT}"]', f'["{PREBUILT}", "second/{PREBUILT}"]')
    lib = provider / PREBUILT
    original = lib.read_bytes()
    unit = provider / "bridge.c"
    body = unit.read_bytes()
    # Change just the target CPU as in native_binding_tests.check_prebuilt.
    if MAC:
        incompatible = original[:4] + bytes.fromhex("07000001") + original[8:]
    else:
        obj = (provider / "add.o").read_bytes()
        offset, wrong = (0, b"\x4c\x01") if os.name == "nt" else (18, b"\xb7\x00")
        incompatible = indexed_archive([obj[:offset] + wrong + obj[offset+2:]], [(b"simple_add", 0)])
    cases = [
        ("missing file", None, (f"native.libraries path '{PREBUILT}'",)),
        ("missing symbol", original.replace(b"simple_add", b"unused_add"),
         ("no explicitly supplied native library provides 'simple_add'",)),
        ("wrong target", incompatible, ("native library 1", "incompatible")),
        ("duplicate", original, ("multiple explicitly supplied native libraries provide 'simple_add'",)),
        ("wrong prototype", original, ("conflicting types", "simple_add", "add.h:1:", "main.meo:2:")),
        ("unit shadow", original, ("native.units cannot define linked binding 'simple_add'", "main.meo:2:")),
    ]
    results = {}
    for mode in ("release", "debug", "library"):
        library = mode == "library"
        where = provider if library else app
        flags = ["--debug"] if mode == "debug" else []
        preserved = "previous bundles preserved" if library else "previous executable preserved"
        if library:
            source = provider / "src/adder/main.meo"
            put(source, source.read_text(encoding="utf8").replace("public int64", 'export "C" int64'))

        def build(expected=()):
            process = subprocess.run([compiler, "build", *flags], cwd=where, env=env,
                                     capture_output=True, text=True, encoding="utf8", timeout=120)
            errors = [line for line in process.stderr.splitlines()
                      if not (MAC and line.endswith(": replacing existing signature"))]
            if (process.returncode != int(bool(expected)) or bool(errors) != bool(expected)
                    or any(part not in process.stderr for part in expected)
                    or (expected and (process.stdout or preserved not in process.stderr))
                    or any(staging.iterdir())):
                raise RuntimeError((mode, expected, process, list(staging.iterdir())))
            if not expected:
                product = Path(process.stdout.strip())
                if library:
                    if (not any(p.suffix in (".dll", ".so", ".dylib") for p in product.iterdir())
                            or "_sum" not in (product / "adder.h").read_text(encoding="utf8")):
                        raise RuntimeError(product)
                else:
                    run = subprocess.run([product], cwd=app, env=env, capture_output=True,
                                         text=True, timeout=30)
                    if run.returncode or run.stderr or run.stdout.splitlines() != ["9"]:
                        raise RuntimeError(run)

        build()
        before = published(where)
        if mode == "debug" and "debug/addapp.meodbg.json" not in before:
            raise RuntimeError(before)
        for label, variant, expected in cases:
            if variant is not original:
                lib.rename(provider / "held")
                if variant is not None:
                    lib.write_bytes(variant)
            if label == "duplicate":
                put(manifest, both)
            if label == "wrong prototype":
                put(provider / "add.h", "double simple_add(double, double);\n")
            if label == "unit shadow":
                unit.write_bytes(body + DEFINITION.encode())
            paths = set(root.rglob("*"))
            try:
                build(expected)
                if published(where) != before or set(root.rglob("*")) != paths:
                    raise RuntimeError((mode, label, "changed output or leaked staging files"))
            finally:
                if variant is not original:
                    lib.unlink(missing_ok=True)
                    (provider / "held").rename(lib)
                put(manifest, base)
                put(provider / "add.h", PROTOTYPE)
                unit.write_bytes(body)
        build()
        results[mode] = dict(rejected=[label for label, _, _ in cases], preserved=before,
                             repaired=published(where))
        print("PASS C unit provider validation, rollback, cleanup and repair", mode, flush=True)
    return results


def adapter_shared(compiler, root, env):
    """Gate the shared provider by its C spelling and omit the dormant inputs entirely."""
    from native_delivery_tests import example, run

    app, provider = example(compiler, root, "shared")
    # A sibling package has no C edge from the selected adapter. Leave
    # its files absent so any graph-wide retention is a hard failure.
    sibling = root / "dormant"
    (sibling / "src/dormant").mkdir(parents=True)
    put(sibling / "meo.toml", '[package]\nname="dormant"\nkind="library"\n[native]\n'
        'headers=["absent.h"]\nlibraries=["missing.a"]\n')
    put(sibling / "src/dormant/main.meo", 'module dormant;\nextern "C" c_int missing();\n'
        'public int64 unused() { unsafe { return missing(); } }\n')
    with (app / "meo.toml").open("a") as out:
        out.write('dormant={path="../dormant"}\n')
    main = app / "src/addapp/main.meo"
    put(main, main.read_text().replace("void main()", "import dormant;\nvoid main()"))
    shared = next(provider.glob("adder.dll" if os.name == "nt" else "libadder.*"))
    dead = "absent" + shared.suffix
    put(provider / "meo.toml", '[package]\nname="adder"\nkind="library"\n[native]\n'
        'source="bridge.h"\nunits=["bridge.c"]\nheaders=["add.h","absent.h"]\n'
        f'libraries=["{shared.name}","{dead}"]\nlinked_symbols=["simple_add","unused_add"]\n'
        '[native.select]\n"bridge.c"=["bridge_sum"]\n"add.h"=["simple_add"]\n'
        f'"{shared.name}"=["simple_add"]\n"absent.h"=["unused_add"]\n"{dead}"=["unused_add"]\n')
    put(provider / "bridge.h", "int bridge_sum(int,int);\n")
    # Only the expanded function address mentions the provider. Neither
    # the inactive branch nor the unused prototype should trigger selection.
    put(provider / "bridge.c", '#include "add.h"\n#define ADD(name) name##_add\n'
        '#if 0\nint dead(void) { return unused_add(1, 2); }\n#endif\n'
        'int bridge_sum(int a, int b) { int (*call)(int,int) = ADD(simple); return call(a,b); }\n')
    alias = EXTERN.replace("simple_add", "vendorAdd").replace(";", ' as "simple_add";')
    put(provider / "src/adder/main.meo", "module adder;\n" + alias + EXTERN.replace("simple_add", "unused_add") +
        'extern "C" c_int bridge_sum(c_int v_a, c_int v_b);\n'
        'public int64 sum() { unsafe { return bridge_sum(4,5); } }\n')
    run(compiler, "check", cwd=app, env=env)
    if open_diagnostics(compiler, app, env):
        raise RuntimeError("unexpected shared adapter diagnostics")
    exe = Path(run(compiler, "build", cwd=app, env=env))
    # Ship only this shared library beside the executable. Test the normal
    # command, then launch the image from an empty directory with no PATH tools.
    shutil.copy2(shared, exe.parent)
    empty = root / "empty"
    empty.mkdir()
    isolated = {k: v for k, v in env.items() if k.upper() in ("SYSTEMROOT", "WINDIR", "TEMP", "TMP")}
    isolated["PATH"] = str(empty)
    if sys.platform == "linux":
        isolated["LD_LIBRARY_PATH"] = str(exe.parent)
    if (run(compiler, "run", cwd=app, env=dict(env, **isolated)) != "9" or
            run(exe, cwd=empty, env=isolated) != "9"):
        raise RuntimeError("shared adapter output")
    print("PASS selective shared C unit, absent unrelated inputs and isolated runtime", flush=True)
    return dict(provider=shared.name, provider_sha256=digest(shared), output=9,
                pruned=["absent.h", dead, "dormant"])


def adapter_matrix(compiler, root, env, historical):
    env.pop("MEO_TRACE_NATIVE_BYTES", None)
    cases = []
    for name, decl, expr in [("bridge-only", "", "bridge_sum(4,5)"),
                             ("unused-extern", EXTERN, "bridge_sum(4,5)"),
                             ("control", EXTERN, "simple_add(2,2) + bridge_sum(2,3)")]:
        cases.append(adapter_case(compiler, root / name, env, name, decl, expr, historical))
        print("PASS adapter baseline" if historical else "PASS adapter linking", name, flush=True)
    provider = root / "control/adder"
    lines = {file: len((provider / file).read_bytes().splitlines())
             for file in ("bridge.h", "bridge.c", "add.h", "provider.c")}
    result = dict(platform=sys.platform, compiler=digest(compiler), provider=PREBUILT,
                  manual_c_lines=lines, cases=cases)
    if not historical:
        result["shared"] = adapter_shared(compiler, root / "shared", env)
        result["provider_checks"] = adapter_rejections(compiler, root / "unused-extern", env)
    return result


def exercise(compiler, root, env, kind, dep, baseline=False, controls=False, measure=False):
    app, provider = project_files(compiler, root, kind, dep, env)
    commands = []

    def run(*args, reject=(), where=app):
        trace = measure and args == ("build",) and where == app and not reject
        environment = dict(env, MEO_TRACE_NATIVE_BYTES="1") if trace else env
        start = time.monotonic()
        result = subprocess.run([compiler, *args], cwd=where, env=environment, text=True,
                                encoding="utf8", capture_output=True, timeout=120)
        elapsed = round((time.monotonic() - start) * 1000, 2)
        commands.append(dict(args=list(args), status=result.returncode,
                             stdout=result.stdout.strip().replace(str(root), "<root>"),
                             stderr=result.stderr.strip().replace(str(root), "<root>"), ms=elapsed))
        unexpected = [line for line in result.stderr.splitlines()
                      if not (MAC and line.endswith(": replacing existing signature"))]
        if trace and not result.returncode:
            if len(unexpected) != 1 or not re.fullmatch(r"MEO generated C bytes: [1-9][0-9]*", unexpected[0]):
                raise RuntimeError(result)
            record["generated_c_bytes"] = int(unexpected.pop().split()[-1])
        if (result.returncode != int(bool(reject)) or any(s not in result.stderr for s in reject)
                or (not baseline and not reject and unexpected)):
            raise RuntimeError((root.name, args, reject, result))
        return result.stdout.strip()

    linked = kind in ("prebuilt", "mixed")
    old = baseline and linked
    diagnostics = open_diagnostics(compiler, app, env)
    run("check", reject=(OLD_ERROR,) if old else ())
    if (old and not any(OLD_ERROR in d["message"] for d in diagnostics)) or (not old and diagnostics):
        raise RuntimeError((root.name, diagnostics))
    if controls and not dep and kind == "prebuilt":
        verify_analysis(compiler, app, env)
        print("PASS analysis without toolchain, ownership, edits, cancellation, roots and close", flush=True)
    record = dict(kind=kind, dependency=dep, commands=commands,
                  diagnostics=diagnostics, c_lines=sum(len(p.read_bytes().splitlines())
                  for p in provider.iterdir() if p.suffix in (".c", ".h")))
    if old and sys.platform.startswith("linux"):
        run("build", reject=("--ld-path", "unused"))
        return record
    run("build")
    output = app / "build" / ("addapp" + compiler.suffix)
    record.update(bytes=output.stat().st_size, sha256=digest(output))
    if run("run") != "9":
        raise RuntimeError(commands)
    if controls:
        run("build", "--debug")
        before = published(app)
        debug = "debug/" + output.name
        if not {output.name, debug, "debug/addapp.meodbg.json"} <= before.keys():
            raise RuntimeError(before)

        def reject_builds(*expected):
            for flags in [(), ("--debug",)]:
                run("build", *flags, reject=expected)
                if published(app) != before:
                    raise RuntimeError("rejected build changed previous outputs")

        if kind == "unit":
            put(app / "add.c", "#error deliberate unit rejection\n")
            reject_builds("add.c:1:", "deliberate unit rejection")
        if kind == "prebuilt" and not dep:
            # Native files are validated only by build, never by check or LSP.
            header = app / "add.h"
            put(header, "double simple_add(double, double);\n")
            run("check")
            if open_diagnostics(compiler, app, env):
                raise RuntimeError("header validation ran during analysis")
            reject_builds("conflicting types", "simple_add", "add.h:1:",
                          "main.meo:3:" + str(EXTERN.index("simple_add") + 1) + ":")
            put(header, PROTOTYPE)
            lib = app / PREBUILT
            lib.rename(app / "held")
            try:
                reject_builds(PREBUILT)
            finally:
                (app / "held").rename(lib)
            if run("run") != "9":
                raise RuntimeError("native project did not recover")
        if dep:
            # A library bundle is published as a directory, including its API.
            source = provider / "src/adder/main.meo"
            put(source, source.read_text().replace("public int64", 'export "C" int64'))
            run("build", where=provider)
            saved = published(provider)
            if not any(p.endswith((".dll", ".dylib", ".so")) for p in saved):
                raise RuntimeError(saved)
            put(provider / "add.h", "double simple_add(double, double);\n")
            run("build", where=provider, reject=("conflicting types", "add.h:1:", "main.meo:2:"))
            if published(provider) != saved:
                raise RuntimeError("rejected library build changed previous bundle")
    return record


def check_installed_native(compiler, work, env):
    exercise(compiler, work / "offline", env, "prebuilt", False, controls=True)
    print("PASS installed native prebuilt, header checks, rollback and repair", flush=True)


def check_resource_projects(compiler, work, env):
    # Use the build suite's existing acceptance table as the oracle. This
    # project deliberately has no native implementation to link.
    from native_resource_flow_tests import ACCEPT, API, END, REJECT
    subprocess.run([compiler, "create", "cli", "rcheck"], cwd=work, env=env,
                   check=True, capture_output=True, timeout=30)
    app = work / "rcheck"
    source = app / "src/rcheck/main.meo"
    for body, diagnostic in REJECT + [(case, None) for case in ACCEPT]:
        put(source, "module rcheck;\n" + API + body + END)
        result = subprocess.run([compiler, "check"], cwd=app, env=env, text=True,
                                capture_output=True, timeout=30)
        if (result.returncode != int(bool(diagnostic)) or result.stdout or
                (diagnostic and diagnostic not in result.stderr) or
                (not diagnostic and result.stderr)):
            raise RuntimeError((body, diagnostic, result))
    if (app / "build").exists():
        raise RuntimeError("resource checks produced build artifacts")
    print(f"PASS native analysis, {len(REJECT)} diagnostics and {len(ACCEPT)} accepted cases")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--baseline", action="store_true", help="require the original 13.15 failures")
    modes.add_argument("--adapter-baseline", action="store_true",
                       help="reproduce the three 15.1 C unit to prebuilt library cases only")
    modes.add_argument("--adapter-link", action="store_true",
                       help="verify C unit libraries, diagnostics, rollback and repair")
    parser.add_argument("--report", type=Path)
    modes.add_argument("--measure-archive", type=Path,
                       help="Verify the matching release and measure the staged application C files")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    report = {"platform": sys.platform, "compiler": digest(compiler), "baseline": args.baseline,
              "cases": []}
    env = dict(os.environ)
    if (compiler.parent / "llvm").is_dir():
        env.pop("MEO_CLANG", None)
    if args.adapter_baseline or args.adapter_link:
        with tempfile.TemporaryDirectory(prefix="meo adapter ") as directory:
            report = adapter_matrix(compiler, Path(directory).resolve(), env, args.adapter_baseline)
        if args.report:
            args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
        return
    if args.measure_archive:
        from check_release_candidate import archive_record, clean_env, verify_install, ROOT
        env = clean_env(None)
        verify_install(compiler.parent, ROOT)
        report["archive"] = archive_record(args.measure_archive.resolve(strict=True))
        if report["archive"]["compiler_sha256"] != report["compiler"]:
            raise RuntimeError("compiler does not match release")
    with tempfile.TemporaryDirectory(prefix="meo native ") as directory:
        if not args.baseline:
            check_resource_projects(compiler, Path(directory).resolve(), env)
        for kind in ("prebuilt", "inline", "unit", "mixed"):
            for dep in (False, True):
                root = Path(directory).resolve() / (kind + ("-dependency" if dep else "-direct"))
                controls = not args.baseline and (kind == "prebuilt" or (kind == "unit" and not dep))
                case = exercise(compiler, root, env, kind, dep, args.baseline, controls,
                                measure=bool(args.measure_archive))
                report["cases"].append(case)
                if args.report:
                    args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
                print("PASS", "baseline" if args.baseline else "native", root.name, flush=True)


if __name__ == "__main__":
    main()
