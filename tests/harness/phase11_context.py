"""Serialized compiler isolation and driver handoff checks, without sweeps."""
import argparse
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
from compiler_sources import sources

FIX = ROOT / "tests/fixtures"
SRC = ROOT / "compiler/src"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--save", required=True, type=Path)
    parser.add_argument("--llvm-root", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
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
        env["ASAN_OPTIONS"] = "detect_leaks=1"
    cc += ["-std=c99", "-DVO4_COUNT_ATTEMPTS", "-DVO4_REPORT_LIVE_BYTES"]
    for path in (ROOT / "compiler/include", SRC, ROOT / "driver", ROOT / "runtime",
                 ROOT / "third_party/tomlc17", FIX):
        cc.extend(["-I", path])

    def probe(name, units):
        exe = out / (name + ".exe")
        cmd = [*cc, FIX / (name + ".c"), *units, "-lm", "-o", exe]
        if sys.platform == "darwin":
            cmd.append("-liconv")
        subprocess.run(cmd, cwd=out, timeout=180, check=True)
        result = subprocess.run([exe], cwd=out, env=env, timeout=30, text=True, capture_output=True)
        (out / (name + ".log")).write_text(result.stdout + result.stderr, encoding="utf8")
        if result.returncode or any(tmp.iterdir()):
            raise RuntimeError((name, result.returncode, result.stdout, result.stderr, list(tmp.iterdir())))
        print("PASS", name, flush=True)
        return result.stderr

    units = [p for group in ("core", "frontend", "sema", "codegen") for p in sources(group)]
    log = probe("compiler_context_probe", [p for p in units if p.name != "emit_c_strings.c"])
    for part in ("invalid.vo4:1: source must be valid UTF-8", "partial.vo4:2: unterminated block comment",
                 "bad.vo4:1: string method 'count'", "helpers/main.vo4:1:", "nested.vo4:1:",
                 "no input files", "control.vo4:1: out of memory", "final 0"):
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
    probe("source_build_probe", [ROOT / "driver/common/source_build.c"])
    probe("package_compile_probe", [])
    probe("generic_pattern_probe", [SRC / "core" / "compiler.c", *units])
    probe("analysis_probe", units)
    analysis_log = (out / "analysis_probe.log").read_text(encoding="utf8")
    if "PASS reusable analysis context, overrides, diagnostics and symbols" not in analysis_log or \
            "final 0" not in analysis_log or "unknown callable function 'missing'" not in analysis_log:
        raise RuntimeError(analysis_log)


if __name__ == "__main__":
    main()
