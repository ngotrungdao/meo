"""Stage disposable x86_64 shell vectors and the Android Studio calculator bundle."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import shutil
import tempfile
from tests.integration.mobile.mobile import ROOT, SAMPLE, build, run


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("compiler", "ndk", "output"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    dest = args.output.resolve()
    tools = args.ndk.resolve() / "toolchains/llvm/prebuilt/linux-x86_64/bin"
    cc = tools / "x86_64-linux-android35-clang"
    env = dict(os.environ, MEO_CLANG=str(cc))
    fixtures = ROOT / "tests"
    dest.mkdir()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        run(cc, "-I", compiler.parent / "stdlib", fixtures / "integration/mobile/providers/mobile_trust.c",
            "-ldl", "-o", dest / "trust", cwd=work)
        for name in ("stdlib/packages/installed_packages/documents", "stdlib/utilities/codec/wave", "stdlib/network/loopback/unavailable", "stdlib/network/loopback/protocol"):
            file = work / (Path(name).name + ".meo")
            source = (TESTS / (name + '.meo')).read_text(encoding="utf8")
            if name.endswith("protocol"):
                # The test image has no OpenSSL 3. Require the documented error
                # for the handshake and still run the full offline frame tests.
                handshake, = [line for line in source.splitlines() if "http.upgrade(" in line]
                source = source.replace(handshake, """
    try { http.upgrade(request); throw Failed(1); }
    catch (http.HttpError providerValue) { check(providerValue.stage == "handshake", 1); }
""")
                source += '\nvoid main() { protocol(); print("offline"); }\n'
            file.write_text(source, encoding="utf8")
            run(compiler, "--target", "android-x86_64", file, cwd=work, env=env)
            shutil.copyfile(file.with_suffix(""), dest / file.stem)
        inputs = work / "inputs"
        (inputs / "src/inputs").mkdir(parents=True)
        (inputs / "meo.toml").write_text('[package]\nname="inputs"\nkind="library"\n')
        shutil.copyfile(fixtures / "interop/export/runtime/c_export_inputs.meo", inputs / "src/inputs/api.meo")
        bundle = Path(run(compiler, "build", "--target", "android-x86_64", cwd=inputs, env=env))
        shutil.copyfile(bundle / "libinputs.so", dest / "libinputs.so")
        run(cc, "-I", bundle, fixtures / "interop/export/providers/c_export_inputs_consumer.c", bundle / "libinputs.so",
            "-Wl,-rpath,$ORIGIN", "-o", dest / "inputs", cwd=work)
        calculator = work / "calculator"
        shutil.copytree(ROOT / "examples/93_c_library", calculator, ignore=shutil.ignore_patterns("build"))
        calc = Path(run(compiler, "build", "--target", "android-x86_64", cwd=calculator, env=env))
        shutil.copytree(calc, dest / "calculator")
        arm = tools / "aarch64-linux-android35-clang"
        calc = Path(run(compiler, "build", "--target", "android-arm64", cwd=calculator,
                        env=dict(os.environ, MEO_CLANG=str(arm))))
        shutil.copytree(calc, dest / "calculator-arm64")
        bundle = build(compiler, work, True)
        (work / "unit.c").rename(work / "program.c")
        run(cc, "-I", work, "-I", bundle, fixtures / "memory/allocations/providers/shared_ledger.c",
            fixtures / "integration/mobile/providers/shared_fault.c", "-lm", "-o", dest / "faults", cwd=work)
        android = Path(run(compiler, "build", "--target", "android-x86_64",
                           cwd=work / "shared", env=env))
        shutil.copyfile(android / "libshared.so", dest / "libshared.so")
        run(cc, "-I", android, SAMPLE / "consumer.c", android / "libshared.so",
            "-Wl,-rpath,$ORIGIN", "-o", dest / "consumer", cwd=work)
    print("PASS Android shell vectors and calculator staging")


if __name__ == "__main__":
    main()
