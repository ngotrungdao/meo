"""Serialized compiler isolation and driver handoff checks, without sweeps."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import os
import subprocess
import sys

ROOT = TESTS.parent
from compiler_sources import sources

FIX = ROOT / "tests"
SRC = ROOT / "compiler/src"


def prepare_probes(description=__doc__, argv=None):
    parser = argparse.ArgumentParser(description=description)
    parser.add_argument("--save", required=True, type=Path)
    parser.add_argument("--llvm-root", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args(argv)
    out = args.save.resolve()
    out.mkdir(parents=True)
    tmp = out / "temp"
    tmp.mkdir()
    env = dict(os.environ, TEMP=str(tmp), TMP=str(tmp), TMPDIR=str(tmp))
    cc = ["/usr/bin/clang"]
    if sys.platform == "win32":
        if not args.llvm_root or args.sanitize:
            parser.error("Windows requires --llvm-root and an unsanitized build")
        tool = args.llvm_root.resolve()
        bin_dir = tool / "llvm/bin"
        cc = [bin_dir / "clang.exe", "--no-default-config", "--target=x86_64-w64-windows-gnu",
              "--sysroot=" + str(tool / "mingw"), "--ld-path=" + str(bin_dir / "ld.lld.exe"),
              "-rtlib=libgcc", "-static"]
    if args.sanitize:
        cc += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-g"]
        env["ASAN_OPTIONS"] = "detect_leaks=0" if sys.platform == "darwin" else "detect_leaks=1"
    cc += ["-std=c99", "-DMEO_COUNT_ATTEMPTS", "-DMEO_REPORT_LIVE_BYTES"]
    for path in (ROOT / "compiler/include", SRC, ROOT / "driver", ROOT / "runtime",
                 ROOT / "third_party/tomlc17", FIX):
        cc.extend(["-I", path])

    def probe(name, units, arguments=(), extra_libraries=()):
        exe = out / (name + ".exe")
        cmd = [*cc, input_path(name + '.c'), *units, "-lm",
               *extra_libraries, "-o", exe]
        if sys.platform == "darwin":
            cmd.append("-liconv")
        subprocess.run(cmd, cwd=out, timeout=180, check=True)
        result = subprocess.run([str(exe), *arguments], cwd=out, env=env,
                                timeout=30, text=True, capture_output=True)
        (out / (name + ".log")).write_text(result.stdout + result.stderr, encoding="utf8")
        if result.returncode or any(tmp.iterdir()):
            raise RuntimeError((name, result.returncode, result.stdout, result.stderr, list(tmp.iterdir())))
        print("PASS", name, flush=True)
        return result.stderr

    units = [p for group in ("core", "frontend", "sema", "codegen") for p in sources(group)]
    return out, probe, units


def check_reuse(out, probe, units):
    log = probe("compiler_context_probe", [p for p in units if p.name != "emit_c_strings.c"])
    for part in ("invalid.meo:1: source must be valid UTF-8", "partial.meo:2: unterminated block comment",
                 "bad.meo:1: string method 'count'", "helpers/main.meo:1:", "nested.meo:1:",
                 "no input files", "control.meo:1: out of memory", "final 0"):
        if part not in log:
            raise RuntimeError(log)
    if (out / "closure-first.c").read_bytes() != (out / "closure-second.c").read_bytes():
        raise RuntimeError("closure identity drifted across rejection")
    first = (out / "a.c").read_bytes()
    if not first or first == (out / "b.c").read_bytes():
        raise RuntimeError("different provider identity did not affect output")
    for path in ("repeat.c", "nested.c"):
        if first != (out / path).read_bytes():
            raise RuntimeError("same project changed: " + path)
    return log


def main():
    from tests.interop.providers.native_analysis_probe import run as probe_native_analysis
    out, probe, units = prepare_probes()
    check_reuse(out, probe, units)
    probe("source_build_probe", [ROOT / "driver/common/source_build.c"])
    probe("package_compile_probe", [ROOT / "driver/common/package_manifest.c",
                                    ROOT / "third_party/tomlc17/tomlc17.c"])
    probe("generic_pattern_probe", [SRC / "core" / "compiler.c", *units])
    probe("analysis_probe", units)
    analysis_log = (out / "analysis_probe.log").read_text(encoding="utf8")
    if "PASS reusable analysis context, overrides, diagnostics and symbols" not in analysis_log or \
            "final 0" not in analysis_log or "unknown callable function 'missing'" not in analysis_log:
        raise RuntimeError(analysis_log)
    probe("analysis_service_probe", units + [
        ROOT / "driver/analysis/analysis_service.c",
        ROOT / "driver/analysis/analysis_snapshot.c",
    ])
    service_log = (out / "analysis_service_probe.log").read_text(encoding="utf8")
    if "PASS driver analysis service snapshots and declaration occurrences" not in service_log or \
            "final 0" not in service_log:
        raise RuntimeError(service_log)
    probe("semantic_analysis_probe", units)
    semantic_log = (out / "semantic_analysis_probe.log").read_text(encoding="utf8")
    if "PASS semantic locals, parameters, fields, members, types and shadowing" not in semantic_log or \
            "final 0" not in semantic_log:
        raise RuntimeError(semantic_log)
    probe_native_analysis(probe, units)
    # The project probe includes the compiler and analysis service under its ledger.
    driver_common = [
        ROOT / "driver/common/package_graph.c",
        ROOT / "driver/common/package_manifest.c",
        ROOT / "driver/common/package_lock.c",
        ROOT / "driver/common/package_native.c",
        ROOT / "third_party/tomlc17/tomlc17.c",
    ]
    if sys.platform == "win32":
        host_units = [
            ROOT / "driver/host/windows/package_paths.c",
            ROOT / "driver/host/windows/package_sources.c",
            ROOT / "driver/host/windows/package_windows_lock.c",
        ]
        stub = out / "package_stdlib_stub.c"
        stub.write_text(
            "#include <stddef.h>\n"
            "wchar_t *package_stdlib_path(void) { return 0; }\n",
            encoding="utf8",
        )
        host_units.append(stub)
        project_libraries = ("-lshell32", "-ladvapi32", "-lntdll")
    else:
        host_units = [
            ROOT / "driver/host/linux/package_linux_paths.c",
            ROOT / "driver/host/linux/package_linux_sources.c",
            ROOT / "driver/host/linux/package_linux_lock.c",
        ]
        project_libraries = ()
    probe("analysis_project_probe",
          [*units, *driver_common, *host_units],
          arguments=(str(FIX / "compiler/analysis/analysis_project"),),
          extra_libraries=project_libraries)
    project_log = (out / "analysis_project_probe.log").read_text(encoding="utf8")
    if "PASS analysis project loader shares in-memory overrides" not in project_log or "final 0" not in project_log:
        raise RuntimeError(project_log)


if __name__ == "__main__":
    main()
