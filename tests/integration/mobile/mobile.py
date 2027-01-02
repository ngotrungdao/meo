"""Build the shared logic as a real project and exercise its exported ABI."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = TESTS.parent
SAMPLE = ROOT / "meow/applications/shared_library"


def run(*args, cwd, env=None, show_stderr=False):
    p = subprocess.run(args, cwd=cwd, env=env, text=True, capture_output=True, timeout=180)
    if p.returncode:
        raise RuntimeError(f"{args}: {p.returncode}\n{p.stdout}\n{p.stderr}")
    if show_stderr:
        print(p.stderr.strip())
    return p.stdout.strip()


def desktop_examples(compiler, cc, flags, work):
    for name, directory, expected in [("calculator", "93_c_library", "42"),
                                      ("stock", "95_stock_library", "widget: 5")]:
        pkg = work / name
        shutil.copytree(ROOT / "examples" / directory, pkg,
                        ignore=shutil.ignore_patterns("build", "meo.lock"))
        bundle = Path(run(compiler, "build", cwd=pkg))
        lib = bundle / (name + ".dll" if os.name == "nt" else
                        "lib" + name + (".dylib" if sys.platform == "darwin" else ".so"))
        if os.name == "nt":
            shutil.copyfile(lib, work / lib.name)
        for lang, standard in [("c", "c99"), ("c++", "c++17")]:
            exe = work / (name + "-client" + compiler.suffix)
            run(cc, *flags, "-x", lang, "-std=" + standard, "-I", bundle, "-c",
                pkg / "consumer.c", "-o", "client.o", cwd=work)
            rpath = [] if os.name == "nt" else ["-Wl,-rpath," + str(bundle)]
            run(cc, *flags, "client.o", lib, *rpath, "-o", exe, cwd=work)
            if run(exe, cwd=work) != expected:
                raise RuntimeError(name + " " + lang + " output mismatch")
        print("PASS", name, "C and C++ shared clients")


def collection_client(compiler, cc, flags, work):
    fixtures = ROOT / "tests"
    run(compiler, "create", "cli", "inputs", cwd=work)
    pkg = work / "inputs"
    source = pkg / "src/inputs/main.meo"
    source.write_text("""module inputs;
import std.console { print };
void main() {
    own List<string> wordsOwner = new List<string>();
    wordsOwner.add("red");
    print(wordsOwner[0]);
}
""", encoding="utf8")
    run(compiler, "build", cwd=pkg)
    if run(compiler, "run", cwd=pkg) != "red":
        raise RuntimeError("string list project output")
    (pkg / "meo.toml").write_text('[package]\nname="inputs"\nkind="library"\n')
    shutil.copyfile(fixtures / "interop/export/runtime/c_export_inputs.meo", source)
    bundle = Path(run(compiler, "build", cwd=pkg))
    lib = bundle / ("inputs.dll" if os.name == "nt" else
                    "libinputs.dylib" if sys.platform == "darwin" else "libinputs.so")
    saved = {path: path.read_bytes() for path in (lib, bundle / "inputs.h")}
    # Use another genuine header under the expected include name. The
    # generated ABI version alone cannot validate the client's prototypes.
    wrong = work / "wrong"
    wrong.mkdir()
    shutil.copyfile(bundle / "inputs.h", wrong / "shared.h")
    mismatch = subprocess.run([cc, *flags, "-std=c99", "-I", wrong, "-fsyntax-only",
                               SAMPLE / "consumer.c"], cwd=work, text=True,
                              capture_output=True, timeout=60)
    if not mismatch.returncode or "meo_p6_shared_" not in mismatch.stderr:
        raise RuntimeError("unexpected mismatched-header result: " + mismatch.stderr)
    source.write_text('module inputs;\nexport "C" int64 broken() { return missing; }\n')
    bad = subprocess.run([compiler, "build"], cwd=pkg, capture_output=True, text=True, timeout=120)
    if (not bad.returncode or "main.meo:2" not in bad.stderr or "missing" not in bad.stderr
            or any(path.read_bytes() != data for path, data in saved.items())):
        raise RuntimeError("invalid library rejection or damaged bundle: " + bad.stderr)
    if os.name == "nt":
        shutil.copyfile(lib, work / lib.name)
    rpath = [] if os.name == "nt" else ["-Wl,-rpath," + str(bundle)]
    exe = work / ("inputs-client" + compiler.suffix)
    run(cc, *flags, "-std=c99", "-I", bundle, fixtures / "interop/export/providers/c_export_inputs_consumer.c",
        lib, *rpath, "-o", exe, cwd=work)
    run(exe, cwd=work)
    print("PASS string views, nested collections, checked copyback and failed build preservation")


def check_project_memory(compiler, cc, flags, work, source, expected, activate=False):
    # The normal project run above is authoritative. Re-run its body with
    # the allocation ledger around the generated program, including teardown.
    raw = work / "probe.meo"
    raw.write_text(source.removeprefix("module portable;"), encoding="utf8")
    run(compiler, "--emit-c", raw, work / "program.c", cwd=work)
    if activate:
        (work / "program.c").rename(work / "launch.c")
        shutil.copyfile(ROOT / "tests/interop/callbacks/providers/mobile_callback.c", work / "program.c")
    exe = work / ("ledger" + compiler.suffix)
    libs = [] if os.name == "nt" else ["-lm", "-pthread"]
    run(cc, *flags, "-std=c99", "-I", work, "-I", compiler.parent / "stdlib",
        "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DISOLATE_PROBE",
        "-DPROCESS_ARGUMENT_PROBE", ROOT / "tests/memory/allocations/providers/allocation_probe.c",
        *libs, "-o", exe, cwd=work)
    p = subprocess.run([exe], cwd=work, capture_output=True, text=True, timeout=30)
    if (p.returncode or p.stdout.strip() != expected or
            not re.search(r"^peak [1-9]\d* final 0$", p.stderr, re.M)):
        raise RuntimeError(f"ledger: {p.returncode}\n{p.stdout}\n{p.stderr}")
    print("PASS project ledger", p.stderr.strip())


def build(compiler, work, snapshot=False):
    pkg = work / "shared"
    shutil.copytree(SAMPLE, pkg, ignore=shutil.ignore_patterns("build", "meo.lock"))
    env = os.environ.copy()
    if snapshot:
        # Test-only SDK input. Observe the translation unit passed to real Clang.
        wrapper = work / "clang"
        wrapper.write_text("""#!/bin/sh
set -eu
for arg do
    case "$arg" in
        *.c) if [ -f "$arg" ] && grep -q meo_p6_shared_report "$arg"; then
                 cp "$arg" "$SDK_TEST_UNIT"
             fi ;;
    esac
done
exec /usr/bin/clang "$@"
""")
        wrapper.chmod(0o700)
        env.update(MEO_CLANG=str(wrapper), SDK_TEST_UNIT=str(work / "unit.c"))
    bundle = Path(run(compiler, "build", cwd=pkg, env=env))
    if snapshot and not (work / "unit.c").is_file():
        raise RuntimeError("Clang did not receive the package translation unit")
    return bundle


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve()
    win = os.name == "nt"
    with tempfile.TemporaryDirectory(prefix="shared-") as tmp:
        work = Path(tmp).resolve()
        run(compiler, "create", "cli", "portable", cwd=work)
        app = work / "portable"
        api = (SAMPLE / "src/shared/api.meo").read_text(encoding="utf8")
        source = api.replace("module shared;", "module portable;\nimport std.console { print };")
        source = source.replace('export "C" ', '') + """
void main() {
    try { report("!"); return; } catch (InvalidRecord errorValue) {}
    print(report("Méo"));
}
"""
        (app / "src/portable/main.meo").write_text(source, encoding="utf8")
        run(compiler, "build", cwd=app)
        actual = run(compiler, "run", cwd=app)
        if actual != r'["M\u00e9o",42]':
            raise RuntimeError(f"unexpected portable project output {actual!a}")
        # TOML grows native arrays using realloc while async enables heap charging.
        fixtures = ROOT / "tests"
        mobile = (fixtures / "integration/mobile/runtime/mobile_lifetime.meo").read_text(encoding="utf8")
        (app / "src/portable/main.meo").write_text(
            'module portable;\nimport std.console { print };\nimport std.paths;\n' + mobile +
            '\nvoid main() { unavailableProcess("start", paths.canonical(".") + '
            '"/meo-no-such-executable"); print("unchanged"); }\n', encoding="utf8")
        run(compiler, "build", cwd=app)
        if run(compiler, "run", cwd=app) != "unchanged":
            raise RuntimeError("missing executable damaged capture buffers")
        print("PASS desktop process start rejection and unchanged capture buffers")
        docs = (fixtures / "stdlib/packages/installed_packages/documents.meo").read_text(encoding="utf8")
        mixed = mobile.replace("exception MobileFailure",
                               docs.replace("void main() {", "void main() { lifecycle();") +
                               "\nexception MobileFailure")
        mixed += """
void application_did_become_active() {
    own List<string> labels = new List<string>();
    labels.add("active");
    try { throw MobileFailure(7); }
    catch (MobileFailure errValue) { if (errValue.stepValue != 7) { throw errValue; } }
    finally { print(labels[0]); }
}
"""
        (app / "src/portable/main.meo").write_text("module portable;\n" + mixed, encoding="utf8")
        run(compiler, "build", cwd=app)
        if run(compiler, "run", cwd=app) != "42":
            raise RuntimeError("async document project failed")
        bundle = build(compiler, work)
        cc = Path("/usr/bin/clang")
        flags = []
        if win:
            cc = compiler.parent / "llvm/bin/clang.exe"
            flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                     "--sysroot=" + str(compiler.parent / "mingw"),
                     "--ld-path=" + str(cc.with_name("ld.lld.exe")), "-rtlib=libgcc", "-static"]
        library = bundle / ("shared.dll" if win else
                            "libshared.dylib" if sys.platform == "darwin" else "libshared.so")
        exe = work / ("consumer.exe" if win else "consumer")
        check_project_memory(compiler, cc, flags, work, source, actual)
        check_project_memory(compiler, cc, flags, work, mixed, "42\nactive\nactive", activate=True)
        desktop_examples(compiler, cc, flags, work)
        collection_client(compiler, cc, flags, work)
        run(cc, *flags, "-std=c99", fixtures / "integration/mobile/providers/mobile_heap.c", "-o", "heap" + compiler.suffix, cwd=work)
        run(work / ("heap" + compiler.suffix), cwd=work)
        print("PASS async documents and heap resize rollback, transfer and zero final charges")
        if win:
            shutil.copyfile(library, work / library.name)
        else:
            flags.append("-Wl,-rpath," + str(bundle))
        run(cc, *flags, "-std=c99", "-I", bundle, SAMPLE / "consumer.c", library, "-o", exe, cwd=work)
        for _ in range(2):
            if run(exe, cwd=work, show_stderr=True) != "shared OK":
                raise RuntimeError("unexpected C output")
        print("PASS shared CLI, C consumer, independent contexts, exception, retry, restart",
              library.stat().st_size, "bytes")


if __name__ == "__main__":
    main()
