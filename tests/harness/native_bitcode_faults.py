"""Fault injection for the offline author process. Run via the bitcode project tests."""
from contextlib import ExitStack
import gc
import json
import os
from pathlib import Path
import subprocess
import tempfile
from unittest.mock import patch
import weakref

import bitcode_macho
import bitcode_object
import prepare_bitcode as author


def _handles():
    if os.name == "nt":
        import ctypes
        count = ctypes.c_ulong()
        if not ctypes.windll.kernel32.GetProcessHandleCount(ctypes.c_void_p(-1), ctypes.byref(count)):
            raise ctypes.WinError()
        return count.value
    return len(os.listdir("/dev/fd"))


def _files(directory):
    return {p.relative_to(directory): p.read_bytes() for p in directory.rglob("*") if p.is_file()}


class _ShortWriter:
    def __init__(self, stream):
        self.stream = stream

    def write(self, data):
        return self.stream.write(memoryview(data)[:-1])


def check_faults(compiler: Path, source: Path, header: Path, exports: list[str], previous: Path,
                 target="macos-arm64", mixed=False) -> dict:
    """Exercise the real author entry point, including its final publication boundary."""
    original = _files(previous)
    inputs = source.read_bytes(), header.read_bytes()
    tools = json.loads(original[Path("preparation.json")])["tool"]["files"]
    modules = author.read_modules(source, inputs[0], target == "macos-arm64")
    converted = [name for name, data, _ in modules if data.startswith(author.BITCODE)]
    if not converted or (mixed and len(converted) == len(modules)):
        raise RuntimeError("expected at least one conversion and the requested native control")
    cache = {}
    total_children = total_streams = 0

    def attempt(destination, fault=None, allocation=0):
        nonlocal total_children, total_streams
        streams, children, invocations = [], [], []
        boundaries = []
        compiled = staged = 0
        cancel = author.Cancellation()
        real_invoke = author.Tool.invoke
        real_popen, real_write = subprocess.Popen, author.write_exact
        real_check = author.Cancellation.check

        def checkpoint(name):
            boundaries.append(name)
            if allocation == len(boundaries):
                raise MemoryError("injected " + name)

        def after(operation):
            def wrapped(*args, **kwargs):
                result = operation(*args, **kwargs)
                checkpoint(operation.__name__)
                return result
            return wrapped

        def track(operation):
            def wrapped(*args, **kwargs):
                stream = operation(*args, **kwargs)
                streams.append(stream)
                return stream
            return wrapped

        def launch(*args, **kwargs):
            child = real_popen(*args, **kwargs)
            children.append(child)
            if fault == "interrupt":
                cancel.request()
            return child

        def check(token):
            if fault == "child allocation" and children:
                raise MemoryError("injected after launch")
            real_check(token)

        def write(stream, data):
            nonlocal staged
            if fault == "compiler input":
                stream = _ShortWriter(stream)
            elif isinstance(stream.name, (str, bytes)) and ".meo-publish-" in os.fsdecode(stream.name):
                staged += 1
                if fault == f"output {staged}":
                    stream = _ShortWriter(stream)
            real_write(stream, data)

        def invoke(tool, args, data):
            nonlocal compiled
            if not invocations:
                invocations.append(weakref.ref(tool))
            key = tuple(args), data
            if args == tool.compile:
                compiled += 1
            # Prime and repair with real Clang. Replay only exact successful
            # compiler requests when exercising unrelated author boundaries.
            if not fault:
                output = real_invoke(tool, args, data)
                cache[key] = output
            elif args == tool.compile and compiled == len(converted) and fault in (
                    "compiler input", "compiler error", "interrupt", "child allocation"):
                output = real_invoke(tool, args, b"invalid IR" if fault == "compiler error" else data)
            else:
                output = cache[key]
            checkpoint("Clang result")
            return output

        def commit(*args):
            checkpoint("commit")
            return rename(*args)

        rename = Path.rename
        with ExitStack() as patches:
            def replace(owner, name, replacement):
                patches.enter_context(patch.object(owner, name, replacement))

            replace(Path, "open", track(Path.open))
            replace(tempfile, "TemporaryFile", track(tempfile.TemporaryFile))
            replace(subprocess, "Popen", launch)
            replace(author.Cancellation, "check", check)
            replace(author.Tool, "invoke", invoke)
            replace(author, "write_exact", write)
            if fault:
                replace(author, "tool_files", lambda cc: tools)
            for owner, names in (
                    (author, ("capture", "prototypes", "read_modules", "check_bitcode", "check_ir")),
                    (bitcode_macho, ("_inspect", "_pack", "_verify")),
                    (bitcode_object, ("elf", "coff", "pack")),
                    (Path, ("read_bytes",)), (json, ("dumps",))):
                for name in names:
                    replace(owner, name, after(getattr(owner, name)))
            replace(Path, "rename", commit)
            try:
                author.prepare(compiler, source, header, destination, exports, cancel, target, mixed)
            except MemoryError as exc:
                if not (allocation or fault == "child allocation") or not str(exc).startswith("injected "):
                    raise
            except InterruptedError as exc:
                if fault != "interrupt" or "interrupted" not in str(exc):
                    raise
            except OSError as exc:
                if fault not in ("compiler input", "output 1", "output 2", "output 3") or "short write" not in str(exc):
                    raise
            except ValueError as exc:
                if (fault != "compiler error" or converted[-1] not in str(exc) or
                        "Clang exited with status" not in str(exc)):
                    raise
            else:
                if fault or _files(destination) != original:
                    raise RuntimeError(("unexpected publication", fault, allocation))

        if any(not stream.closed for stream in streams) or any(p.returncode is None for p in children):
            raise RuntimeError(("open author stream or unreaped child", fault, allocation))
        if fault in ("interrupt", "child allocation", "compiler error") and len(children) != 1:
            raise RuntimeError(("missing live compiler exercise", fault))
        total_children += len(children)
        total_streams += len(streams)
        invocations.extend(weakref.ref(p) for p in children)
        children.clear()
        streams.clear()
        gc.collect()
        if any(ref() is not None for ref in invocations):
            raise RuntimeError(("retained author invocation", fault, allocation))
        return boundaries

    with tempfile.TemporaryDirectory(dir=previous.parent, prefix="faults ") as scratch:
        root = Path(scratch)
        # Replace the input between verification and code generation. The
        # converter and receipt must use the same originally captured bytes.
        original_invoke = author.Tool.invoke
        replaced = False

        def swap(tool, args, data):
            nonlocal replaced
            if args == tool.compile and not replaced:
                replaced = True
                source.write_bytes(b"replaced")
                header.write_bytes(b"replaced")
            return original_invoke(tool, args, data)

        try:
            with patch.object(author.Tool, "invoke", swap):
                baseline = attempt(root / "baseline")
            if not replaced:
                raise RuntimeError("capture replacement missed code generation")
        finally:
            source.write_bytes(inputs[0])
            header.write_bytes(inputs[1])
        # Publication comparison reads files after success. Those operations
        # are outside the author's acquisition and publication lifetime.
        baseline = baseline[:baseline.index("commit") + 1]
        handles = _handles()
        destination = root / "next"

        def verify_previous():
            if (_files(previous) != original or (source.read_bytes(), header.read_bytes()) != inputs or
                    _handles() != handles):
                raise RuntimeError("previous package, input bytes or process handle count changed")

        cases = ["compiler input", "compiler error", "interrupt", "child allocation",
                 "output 1", "output 2", "output 3"]
        for step in [*cases, *range(1, len(baseline) + 1)]:
            try:
                if isinstance(step, int):
                    if attempt(destination, "allocation", step) != baseline[:step]:
                        raise RuntimeError("wrong allocation boundary")
                else:
                    attempt(destination, step)
                if set(root.iterdir()) != {root / "baseline"} or _files(root / "baseline") != original:
                    raise RuntimeError("partial publication, staged files or altered sibling")
                verify_previous()
            except Exception as exc:
                raise RuntimeError(f"bitcode fault {step}: {exc}") from exc
        attempt(destination)
        verify_previous()
        if set(root.iterdir()) != {root / "baseline", destination}:
            raise RuntimeError("unexpected output after repair")
    return dict(allocation_failures=len(baseline) + 1, short_writes=4, compiler_failures=1,
                interrupted=1, reaped=total_children, closed_streams=total_streams,
                live_handles_delta=0, retained_invocations=0, captured_before_replacement=True, repaired=True)
