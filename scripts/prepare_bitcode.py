"""Prepare reviewed C bitcode for Meo's ordinary native archive pipeline.

This is an explicit author tool for trusted build inputs. It never runs from
the package driver. Each output directory is an immutable new publication.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import signal
import stat
import subprocess
import sys
import tempfile
import time

from archive_input import LIMIT
from bitcode_input import BITCODE, read_modules
import bitcode_macho
import bitcode_object
from bitcode_ir import bitstream_producer, check_bitcode, check_ir
from bitcode_macho import prepare_archive


TARGET = "arm64-apple-macos11"
TRIPLE = "arm64-apple-macosx11.0.0"
FLAGS = ["--no-default-config", "-target", TARGET, "-O0", "-ffp-contract=off",
         "-Werror", "-Wno-unused-command-line-argument", "-fintegrated-cc1",
         "-fno-crash-diagnostics"]
DECODE = [*FLAGS, "-S", "-emit-llvm", "-Xclang", "-disable-llvm-passes", "-x", "ir", "-", "-o", "-"]
COMPILE = [*FLAGS, "-c", "-x", "ir", "-", "-o", "-"]
PROFILE = [*FLAGS, "-std=c17", "-c", "-emit-llvm", "-x", "c", "-", "-o", "-"]
TARGETS = {"macos-arm64": (TARGET, TRIPLE),
           "linux-x86_64": ("x86_64-unknown-linux-gnu", "x86_64-unknown-linux-gnu"),
           "windows-x86_64": ("x86_64-w64-windows-gnu", "x86_64-w64-windows-gnu")}
TYPES = {"float": "float", "int": "i32", "long long": "i64", "double": "double"}
TYPE = r"(int|long long|double|float)"
IDENT = r"[a-zA-Z][a-zA-Z0-9_]*"


def fingerprint(data):
    return dict(bytes=len(data), sha256=hashlib.sha256(data).hexdigest())


def tool_files(cc):
    paths = [cc]
    if os.name == "nt":
        paths.extend(sorted(cc.parent.glob("libclang-cpp*.dll")))
        paths.extend(sorted(cc.parent.glob("libLLVM*.dll")))
    else:
        paths.append(cc.with_name("clang.real"))
        library = cc.parents[1] / "lib"
        paths.extend(sorted(p for p in library.iterdir() if p.is_file() and
                            p.name.startswith(("libclang-cpp", "libLLVM"))))
    report = {}
    for path in paths:
        digest = hashlib.sha256()
        with path.open("rb") as source:
            for chunk in iter(lambda: source.read(1024 * 1024), b""):
                digest.update(chunk)
            report[path.name] = dict(bytes=source.tell(), sha256=digest.hexdigest())
    return report


def capture(path):
    if not stat.S_ISREG(path.lstat().st_mode):
        raise ValueError(f"{path}: expected a regular file")
    with path.open("rb") as f:
        before = os.fstat(f.fileno())
        if not stat.S_ISREG(before.st_mode) or not 0 < before.st_size <= LIMIT:
            raise ValueError(f"{path}: invalid input size or file type")
        data = f.read(before.st_size)
        after = os.fstat(f.fileno())
        if (len(data) != before.st_size or before.st_size != after.st_size or
                before.st_mtime_ns != after.st_mtime_ns or before.st_ctime_ns != after.st_ctime_ns):
            raise ValueError(f"{path}: input changed during capture")
        return data


def prototypes(path, data, exports):
    result = {}
    for line, raw in enumerate(data.decode("ascii").splitlines(), 1):
        text = " ".join(raw.split())
        if not text:
            continue
        match = re.fullmatch(TYPE + r" (" + IDENT + r") *\(([^()]*)\) *;", text)
        if not match:
            raise ValueError(f"{path}:{line}: expected one scalar C function prototype")
        kind, name, params = match.groups()
        if name in result:
            raise ValueError(f"{path}:{line}: duplicate prototype for {name}")
        signature = [TYPES[kind]]
        for param in ([] if params.strip() == "void" else params.split(",")):
            arg = re.fullmatch(TYPE + r"(?: " + IDENT + r")?", param.strip())
            if not arg:
                raise ValueError(f"{path}:{line}: expected int, long long, float or double parameter")
            signature.append(TYPES[arg.group(1)])
        result[name] = signature
    if not exports or sorted(exports) != sorted(result):
        raise ValueError(f"{path}: prototypes must exactly match unique --export names")
    return result


class Cancellation:
    """Defer signals through acquisition and cleanup. Only poll at owned boundaries."""
    def __init__(self):
        self.requested = False

    def request(self, *_):
        self.requested = True

    def check(self):
        if self.requested:
            raise InterruptedError("bitcode preparation interrupted")


def write_exact(stream, data):
    if stream.write(data) != len(data):
        raise OSError("short write during bitcode preparation")
    stream.flush()


class Tool:
    def __init__(self, compiler, scratch, cancel, target="macos-arm64", mixed=False):
        self.target = target
        self.mixed = mixed
        arch, self.triple = TARGETS[target]
        self.flags, self.profile_flags, self.decode, self.compile = (
            [arch if flag == TARGET else flag for flag in command]
            for command in (FLAGS, PROFILE, DECODE, COMPILE))
        self.inspect = {"macos-arm64": bitcode_macho._inspect, "windows-x86_64": bitcode_object.coff,
                        "linux-x86_64": bitcode_object.elf}[target]
        if os.environ.get("MEO_CLANG"):
            raise ValueError("unset MEO_CLANG to use the installed toolchain")
        self.cc = compiler.resolve(strict=True).parent / "llvm/bin" / ("clang" + compiler.suffix)
        self.files = tool_files(self.cc)
        self.cancel = cancel
        self.scratch = scratch
        self.environment = {k: v for k, v in os.environ.items() if k.upper() in
                            ("PATH", "SYSTEMROOT", "WINDIR", "COMSPEC", "PATHEXT", "SYSTEMDRIVE")}
        self.environment.update(TEMP=str(scratch), TMP=str(scratch), TMPDIR=str(scratch), LC_ALL="C")

    def invoke(self, args, data):
        # Seekable anonymous files avoid pipe deadlocks (large modules and
        # diagnostics) and let cleanup reap Clang before closing any stream.
        self.cancel.check()
        with (tempfile.TemporaryFile(dir=self.scratch) as source,
              tempfile.TemporaryFile(dir=self.scratch) as output,
              tempfile.TemporaryFile(dir=self.scratch) as errors):
            write_exact(source, data)
            source.seek(0)
            with subprocess.Popen([self.cc, *args], stdin=source, stdout=output, stderr=errors,
                                  cwd=self.scratch, env=self.environment) as child:
                try:
                    while True:
                        self.cancel.check()
                        try:
                            status = child.wait(timeout=0.1)
                            break
                        except subprocess.TimeoutExpired:
                            continue
                finally:
                    if child.poll() is None:
                        child.kill()
                        child.wait()
            self.cancel.check()
            if status:
                errors.seek(0)
                diagnostic = errors.read(8192).decode("utf8", errors="replace").strip()
                raise ValueError(f"Clang exited with status {status}: {diagnostic}")
            output.seek(0)
            return output.read()

    def profile(self):
        # Use the actual installed frontend's producer string and data layout.
        reference = self.invoke(self.profile_flags, b"int other(int); int profile(int x) { return other(x); }\n")
        ir = self.invoke(self.decode, reference).decode("utf8").replace("\r\n", "\n")
        self.reference_ir = ir
        layout = re.search(r'^target datalayout = "([^"]+)"$', ir, re.M)
        ident = re.search(r'^!\d+ = !\{!"([^"]*clang version [^"]+)"\}$', ir, re.M)
        if not layout or not ident or f'target triple = "{self.triple}"' not in ir:
            raise ValueError("cannot identify installed Clang target profile")
        producer = ident.group(1)
        if not re.search(r"clang version (21|23)\.", producer):
            raise ValueError(f"unsupported installed Clang producer {producer}")
        return dict(producer=producer, llvm_ident=bitstream_producer(reference), clang=self.cc.name,
                    target=self.triple, layout=layout.group(1), files=self.files)


def convert(tool, modules, signatures, profile):
    ir_info, providers, types = {}, {}, {}
    for name, data, index in modules:
        try:
            if data.startswith(BITCODE):
                profile_args = (profile["target"], profile["layout"], profile["producer"])
                check_bitcode(data, profile["target"], profile["layout"], profile["llvm_ident"])
                ir = tool.invoke(tool.decode, data).decode("utf8").replace("\r\n", "\n")
                info = check_ir(ir, *profile_args, tool.reference_ir)
            else:
                if not tool.mixed:
                    raise ValueError("mixed input requires explicit review of native signatures")
                defined, imported = tool.inspect(data)
                # Machine code cannot prove C types. The package author must
                # verify every native declaration against the supplied header.
                info = dict(definitions=defined, imports=imported, signatures={
                    key: signatures[key] for key in defined + imported if key in signatures})
            if index is not None and sorted(info["definitions"]) != sorted(index):
                raise ValueError("archive index does not match the member definitions")
            for symbol in info["definitions"]:
                if symbol in providers:
                    raise ValueError(f"duplicate definition {symbol} from {providers[symbol]}")
                providers[symbol] = name
            for symbol, signature in info["signatures"].items():
                if types.setdefault(symbol, signature) != signature:
                    raise ValueError(f"incompatible declarations of {symbol}")
            ir_info[name] = info
        except ValueError as exc:
            raise ValueError(f"{name}: {exc}") from exc
    for name, info in ir_info.items():
        for symbol in info["imports"]:
            if symbol not in providers:
                raise ValueError(f"{name}: unexpected import {symbol}")
    if providers.keys() != signatures.keys():
        raise ValueError("external definitions must exactly match the reviewed header and exports")
    for symbol, signature in signatures.items():
        if types[symbol] != signature:
            raise ValueError(f"{providers[symbol]}: header signature mismatch for {symbol}")

    objects = []
    started = time.perf_counter()
    for name, data, _ in modules:
        try:
            obj = data
            if data.startswith(BITCODE):
                obj = tool.invoke(tool.compile, data)
                # The COFF timestamp is not part of the ABI. Original native
                # members remain byte-identical to the reviewed inputs.
                if tool.target == "windows-x86_64" and obj[:2] == b"\x64\x86" and len(obj) >= 20:
                    obj = obj[:4] + bytes(4) + obj[8:]
            objects.append((name, obj))
        except ValueError as exc:
            raise ValueError(f"{name}: {exc}") from exc
    elapsed = time.perf_counter() - started
    if tool.target == "macos-arm64":
        archive, records = prepare_archive(objects, list(signatures))
    else:
        archive, records = bitcode_object.pack(objects, list(signatures), tool.inspect)
    for (name, data, _), record in zip(modules, records):
        for key in ("definitions", "imports"):
            if sorted(record[key]) != sorted(ir_info[name][key]):
                raise ValueError(f"{name}: native {key} changed from checked input")
        record["input_kind"] = "bitcode" if data.startswith(BITCODE) else "reviewed-native"
        record["input_sha256"] = fingerprint(data)["sha256"]
        record["input_bytes"] = len(data)
    return archive, records, elapsed


def publish(destination, files, cancel):
    # Build a complete sibling tree, including its receipt. No replacement
    # of a previously published package or incremental updates in place.
    stage = Path(tempfile.mkdtemp(dir=destination.parent, prefix=".meo-publish-"))
    try:
        for name, data in files.items():
            cancel.check()
            with (stage / name).open("xb") as out:
                write_exact(out, data)
                os.fsync(out.fileno())
            if (stage / name).read_bytes() != data:
                raise OSError(f"{name}: staged bytes failed verification")
        if os.path.lexists(destination):
            raise FileExistsError(f"{destination}: choose a new output directory")
        cancel.check()
        stage.rename(destination)
    except BaseException:
        for name in files:
            (stage / name).unlink(missing_ok=True)
        stage.rmdir()
        raise


def prepare(compiler, source, header, destination, exports, cancel, target="macos-arm64", mixed=False):
    started = time.perf_counter()
    destination = destination.absolute()
    if os.path.lexists(destination):
        raise FileExistsError(f"{destination}: choose a new output directory")
    inputs = capture(source)
    api = capture(header)
    signatures = prototypes(header, api, exports)
    captures = []
    modules = read_modules(source, inputs, target == "macos-arm64", captures)
    with tempfile.TemporaryDirectory(dir=destination.parent, prefix=".meo-convert-") as temp:
        tool = Tool(compiler, Path(temp), cancel, target, mixed)
        profile = tool.profile()
        # Compile the reviewed prototypes in isolation too, so invalid C
        # identifiers and duplicate parameter names cannot reach publication.
        header_args = [*tool.flags, "-std=c17", "-fsyntax-only", "-pedantic-errors", "-x", "c", "-"]
        try:
            tool.invoke(header_args, api)
        except ValueError as exc:
            raise ValueError(f"{header}: {exc}") from exc
        archive, records, elapsed = convert(tool, modules, signatures, profile)
        if tool_files(tool.cc) != tool.files:
            raise ValueError("Clang installation changed during preparation")
    receipt = dict(format=1, input=dict(name=source.name, **fingerprint(inputs)),
                   header=dict(name=header.name, **fingerprint(api)), tool=profile,
                   options=dict(profile=tool.profile_flags, header=header_args, decode=tool.decode, compile=tool.compile),
                   external_inputs=captures,
                   exports=signatures, members=records, runtime_dependencies=[],
                   outputs={"api.h": fingerprint(api), "library.a": fingerprint(archive)})
    files = {"api.h": api, "library.a": archive,
             "preparation.json": (json.dumps(receipt, sort_keys=True, indent=2) + "\n").encode()}
    metrics = dict(tool_bytes=sum(f["bytes"] for f in tool.files.values()),
                   conversion_ms=round(elapsed * 1000, 3), members=len(records))
    metrics["elapsed_ms"] = round((time.perf_counter() - started) * 1000, 3)
    publish(destination, files, cancel)
    return metrics


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", choices=TARGETS, default="macos-arm64")
    parser.add_argument("--reviewed-native", action="store_true",
                        help="I verified the native members' ABI against the header")
    parser.add_argument("--compiler", type=Path, required=True, help="installed Meo compiler")
    parser.add_argument("--input", type=Path, required=True, help="C bitcode file or indexed archive")
    parser.add_argument("--header", type=Path, required=True, help="reviewed scalar C prototypes")
    parser.add_argument("--output", type=Path, required=True, help="new version directory")
    parser.add_argument("--export", dest="exports", action="append", required=True,
                        help="one reviewed external C definition (repeat for each)")
    args = parser.parse_args()
    cancel = Cancellation()
    previous = {}
    try:
        for sig in (signal.SIGINT, signal.SIGTERM):
            previous[sig] = signal.signal(sig, cancel.request)
        result = prepare(args.compiler, args.input, args.header, args.output, args.exports, cancel,
                         args.target, args.reviewed_native)
        print(json.dumps(result, sort_keys=True))
        return 0
    except (ValueError, OSError, MemoryError, KeyboardInterrupt) as exc:
        reason = str(exc) or type(exc).__name__
        print(f"{args.input}: {reason}", file=sys.stderr)
        return 1
    finally:
        for sig, handler in previous.items():
            signal.signal(sig, handler)


if __name__ == "__main__":
    sys.exit(main())
