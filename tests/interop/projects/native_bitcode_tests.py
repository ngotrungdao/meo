"""Offline bitcode compatibility, publication and native-inspector controls."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
import tests

import argparse
import json
import os
import struct
import subprocess
import sys
import tempfile

from tests.interop.projects.native_bitcode_fixture import indexed_bitcode
from tests.interop.projects.native_delivery_tests import ROOT, WINDOWS, run
from tests.interop.projects.native_project_tests import digest, project_files, published, put

import prepare_bitcode as author
from bitcode_ir import check_bitcode
from bitcode_macho import prepare_archive

TOOL = ROOT / "scripts/prepare_bitcode.py"
STEP = "int step(int x) { return x+1; }\n"
CHAIN = "int step(int); int chain(int x) { return step(x); }\n"
HEADER = "int chain(int x);\nint step(int x);\n"
FLAGS = ["-target", author.TARGET, "-std=c17", "-ffp-contract=off", "-O0", "-c"]


def must_reject(action, reason):
    try:
        action()
    except ValueError as exc:
        if reason not in str(exc):
            raise
        return
    raise RuntimeError("accepted " + reason)


def check_native(root, cc, archive, env, sanitizer):
    flags = ["-std=c99", "-I", ROOT / "driver"]
    if WINDOWS:
        flags += ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                  "--sysroot=" + str(cc.parents[2] / "mingw"), "-fuse-ld=lld", "-static"]
    if sanitizer:
        flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
        env = dict(env, ASAN_OPTIONS="detect_leaks=1")
    check = root / ("inspect" + cc.suffix)
    run(cc, *flags, ROOT / "tests/interop/projects/providers/native_bitcode_probe.c", ROOT / "driver/common/native_symbols.c",
        ROOT / "driver/native/macho64/native_macho_archive.c", "-o", check, cwd=root, env=env)
    run(check, archive, cwd=root, env=env)


def check(args, root):
    compiler = args.compiler.resolve(strict=True)
    cc = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1")
    for name in ("MEO_CLANG", "SDKROOT", "CPATH", "C_INCLUDE_PATH"):
        env.pop(name, None)
    app, pkg = project_files(compiler, root / "consumer", "unit", True, env)
    if run(compiler, "run", cwd=app, env=env) != "9":
        raise RuntimeError("native control failed")
    previous = published(app)

    def compile_c(label, source, *options, native=False):
        put(root / (label + ".c"), source)
        name = label + (".o" if native else ".bc")
        run(cc, *FLAGS, *options, *([] if native else ["-emit-llvm"]),
            label + ".c", "-o", name, cwd=root, env=env)
        return (root / name).read_bytes()

    step = compile_c("step", STEP)
    chain = compile_c("chain", CHAIN)
    native = compile_c("native", STEP, native=True)
    pair = indexed_bitcode([("chain.bc", chain, ["chain"]), ("step.bc", step, ["step"])])
    archive = root / "pair.a"
    archive.write_bytes(pair)
    header = root / "review.h"
    put(header, HEADER)
    put(root / "one.h", "int step(int);\n")
    exports = ["chain", "step"]
    bundle = compiler.parent
    toolchain_bytes = sum(p.stat().st_size for name in ("llvm", "mingw")
                          for p in (bundle / name).rglob("*") if not p.is_symlink() and p.is_file())
    report = dict(compiler=digest(compiler), host=sys.platform, toolchain_bytes=toolchain_bytes, rejected=[])

    def invoke(source, output, api=header, symbols=exports, reason=None, member=None):
        result = subprocess.run([sys.executable, "-B", TOOL, "--compiler", compiler,
                                 "--input", source, "--header", api, "--output", output,
                                 *(a for name in symbols for a in ("--export", name))],
                                cwd=root, text=True, capture_output=True, env=env, timeout=90)
        if any(root.glob(".meo-*")):
            raise RuntimeError("author staging leaked")
        if reason:
            if (result.returncode != 1 or result.stdout or "Traceback" in result.stderr or
                    reason not in result.stderr or source.name not in result.stderr or
                    (member and member not in result.stderr)):
                raise RuntimeError((source, reason, result))
            return
        if result.returncode:
            raise RuntimeError(result.stderr)
        receipt = json.loads((output / "preparation.json").read_bytes())
        if (receipt["input"]["sha256"] != digest(source) or receipt["header"]["sha256"] != digest(api)
                or (output / "api.h").read_bytes() != api.read_bytes() or receipt["runtime_dependencies"]
                or sorted(receipt["exports"]) != sorted(symbols) or any(
                    digest(output / f) != receipt["outputs"][f]["sha256"] for f in ("api.h", "library.a"))):
            raise RuntimeError(receipt)
        return dict(receipt=receipt, **json.loads(result.stdout))

    report["single"] = invoke(root / "step.bc", root / "one", root / "one.h", ["step"])
    final = root / "verified"
    report["indexed"] = invoke(archive, final)
    checked = final / "library.a"
    before = {p.name: digest(p) for p in final.iterdir()}
    check_native(root, args.sanitize_cc.resolve() if args.sanitize_cc else cc,
                 checked, env, bool(args.sanitize_cc))
    # Deliver just the two native files to a real dependency. A foreign
    # target must reject Mach-O without replacing the original application.
    put(pkg / "meo.toml", '[package]\nname="adder"\nkind="library"\n[native]\n'
                         'headers=["api.h"]\nlibraries=["library.a"]\n')
    put(pkg / "src/adder/main.meo", 'module adder;\nextern "C" c_int chain(c_int xValue);\n'
                                   'public int64 sum() { unsafe { return chain(8); } }\n')
    (pkg / "api.h").write_bytes((final / "api.h").read_bytes())
    (pkg / "library.a").write_bytes(checked.read_bytes())
    if sys.platform == "darwin":
        if run(compiler, "run", cwd=app, env=env) != "9":
            raise RuntimeError("wrong prepared provider result")
        previous = published(app)
    else:
        run(compiler, "build", cwd=app, env=env, error="malformed, unsupported, or incompatible")
        if previous != published(app):
            raise RuntimeError("foreign object damaged published output")
    print("PASS single module and indexed library, driver target, definitions and references", flush=True)
    if args.llvm_ar:
        for fmt in ("gnu", "darwin"):
            path = root / (fmt + ".a")
            run(args.llvm_ar.resolve(), "--format=" + fmt, "rcs", path, "chain.bc", "step.bc", cwd=root)
            invoke(path, root / fmt)
            if digest(root / fmt / "library.a") != digest(checked):
                raise RuntimeError("real LLVM archive changed conversion")
            print("PASS real llvm-ar", fmt, flush=True)

    # Change one captured property at a time. Every failing member must
    # be diagnosed before a new package can be observed.
    def reject(label, data, reason, member=None, api=HEADER):
        bad = root / "rejected.a"
        bad.write_bytes(data)
        put(root / "rejected.h", api)
        destination = root / "next"
        invoke(bad, destination, root / "rejected.h", reason=reason, member=member)
        if destination.exists() or before != {p.name: digest(p) for p in final.iterdir()}:
            raise RuntimeError("rejection changed publication")
        report["rejected"].append(label)

    def bad_member(label, data, reason):
        reject(label, indexed_bitcode([("chain.bc", chain, ["chain"]), ("bad.bc", data, ["step"])]),
               reason, "bad.bc")

    invoke(archive, final, reason="new output directory")
    reject("archive truncation", pair[:-1], "truncated", "step.bc")
    reject("index offset", pair[:72] + bytes(4) + pair[76:], "index offset")
    reject("index mismatch", pair.replace(b"_step\0", b"_swap\0", 1), "index", "step.bc")
    reject("thin", b"!<thin>\n", "thin bitcode")
    reject("header type", pair, "signature mismatch", "step.bc", HEADER.replace("int step", "double step"))
    reject("header policy", pair, "prototype", "rejected.h:1", "#include <stdio.h>\n" + HEADER)
    bad_member("native mixed", native, "mixed")
    bad_member("nested", pair, "nested")
    bad_member("truncated module", step[:len(step)//2], "bitcode")
    bad_member("foreign deployment", compile_c("other", STEP, "-target", "arm64-apple-macos12"), "target")
    bad_member("optimized", compile_c("optimized", STEP, "-O2"), "optimization")
    bad_member("contracted", compile_c("fast", "double step(double x){ return x*x+x; }\n",
                                      "-ffast-math"), "optimization")
    # Use the same source path, so different filenames cannot mask
    # identical producer output. Some Clang 21 builds emit ordinary BC
    # for -O0 -flto=full. A distinct LTO module must always be rejected.
    for kind in ("thin", "full"):
        name = "lto-" + kind
        module = root / (name + ".bc")
        run(cc, *FLAGS, "-flto=" + kind, "step.c", "-o", module, cwd=root, env=env)
        report[name] = dict(sha256=digest(module), identical_to_ordinary=module.read_bytes() == step)
        def canonical(path):
            result = subprocess.run([cc, *author.DECODE], input=path.read_bytes(), cwd=root, env=env,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True, timeout=60)
            return result.stdout

        # Apple Clang may order bitstream records differently while
        # exposing the same unmarked module and function attributes.
        same_ir = canonical(module) == canonical(root / "step.bc")
        report[name]["identical_ir"] = same_ir
        if kind == "full" and same_ir:
            run(cc, *FLAGS, "-flto=full", "-funified-lto", "step.c", "-o", module, cwd=root, env=env)
            report[name]["unified_sha256"] = digest(module)
            name += "-unified"
        bad_member(name, module.read_bytes(), "LTO")
    bad_member("unexpected import", compile_c("foreign", "int absent(int); int step(int x){return absent(x);}\n"),
               "unexpected import")
    bad_member("ABI mismatch", compile_c("wrong", "double step(double x){return x;}\n"),
               "incompatible declarations")

    profile = report["single"]["receipt"]["tool"]
    # A genuine module with the same Clang major and a stale producer string.
    ir = run(cc, *FLAGS, "-S", "-emit-llvm", "step.c", "-o", "-", cwd=root, env=env)
    if profile["producer"] not in ir:
        raise RuntimeError("producer missing from reference IR")
    put(root / "stale.ll", ir.replace(profile["producer"], "incompatible clang version 0.0.0") + "\n")
    run(cc, "-target", author.TARGET, "-emit-llvm", "-c", "-x", "ir", "stale.ll", "-o", "stale.bc",
        cwd=root, env=env)
    bad_member("producer", (root / "stale.bc").read_bytes(), "producer")
    must_reject(lambda: check_bitcode(step, author.TRIPLE, "invalid", profile["llvm_ident"]), "data layout")
    must_reject(lambda: check_bitcode(step, author.TRIPLE, profile["layout"], "clang version 0.0"), "producer")
    must_reject(lambda: prepare_archive([("wrong.o", native[:4] + bytes(4) + native[8:])], ["step"]), "arm64")
    must_reject(lambda: prepare_archive([("short.o", native[:-1])], ["step"]), "short.o")
    must_reject(lambda: prepare_archive([("chain.o", compile_c("call", CHAIN, native=True))], ["chain"]),
                "unexpected import")
    if step[:4] == b"\xde\xc0\x17\x0b":
        start, size = struct.unpack_from("<II", step, 8)
        raw = root / "raw.bc"
        raw.write_bytes(step[start:start + size])
        invoke(raw, root / "raw", root / "one.h", ["step"])
        if digest(root / "raw/library.a") != digest(root / "one/library.a"):
            raise RuntimeError("wrapper changed prepared bytes")
    print("PASS", len(report["rejected"]), "rejected inputs, producer, layout and native checks", flush=True)

    from tests.interop.projects.native_bitcode_faults import check_faults
    report["faults"] = check_faults(compiler, archive, header, exports, final)
    print("PASS author failure, interruption and repair", report["faults"], flush=True)
    if not previous or published(app) != previous or before != {p.name: digest(p) for p in final.iterdir()}:
        raise RuntimeError("previous outputs changed")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--llvm-ar", type=Path, help="also compare real GNU and Darwin input indexes")
    parser.add_argument("--sanitize-cc", type=Path, help="system Clang with ASan, UBSan and leak detection")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo bitcode author ") as directory:
        result = check(args, Path(directory).resolve())
    if args.report:
        put(args.report, json.dumps(result, indent=2) + "\n")
