"""Phase 15.2I. Run only the bounded desktop candidate checks, serially."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import gc
import ctypes
import json
import os
import re
import subprocess
import sys
import tempfile
import time

from tests.interop.projects.native_delivery_tests import ROOT, WINDOWS, run
from tests.interop.projects.native_project_tests import MAC, digest
from tests.distribution.release.check_release_candidate import clean_env, isolated_project, native_dependencies, check_shutdown
from tests.support.runner import load_entries

GROUPS = {
    "packages": ["native-framework-projects", "native-archive-projects", "native-archive-expansion",
                 "native-bitcode-preparation", "native-bitcode-projects", "native-bitcode-archives"],
    "apple": ["native-objc-projects", "native-objc-bindings", "native-objc-blocks",
              "native-objc-frameworks", "native-objc-ordinary"],
    "reuse": [],
    "installation": ["debug-dap", "lsp-reuse"],
}


def files():
    if WINDOWS:
        # Count CRT file descriptors independently of the process-wide Windows
        # handle count, which also includes internal interpreter timers and events.
        limit = ctypes.CDLL("ucrtbase")._getmaxstdio()
        result = []
        for i in range(limit):
            try:
                os.fstat(i)
            except OSError:
                continue
            result.append(i)
        return result
    return sorted(int(i) for i in os.listdir("/dev/fd") if i.isdecimal())


def descriptors():
    if WINDOWS:
        n = ctypes.c_ulong()
        if not ctypes.windll.kernel32.GetProcessHandleCount(ctypes.c_void_p(-1), ctypes.byref(n)):
            raise ctypes.WinError()
        return n.value
    return len(os.listdir("/dev/fd"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--group", choices=GROUPS, required=True)
    parser.add_argument("--report", required=True, type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    install = compiler.parent
    entries = {e["id"]: e for e in load_entries()}
    env = clean_env(None)
    cc = install / "llvm/bin" / ("clang" + compiler.suffix)
    data = dict(platform=sys.platform, compiler=digest(compiler), clang=digest(cc), checks={})
    names = list(GROUPS[args.group])
    if args.group == "packages" and MAC:
        names.extend(["macos-thin-archive-projects", "external-sdk"])
    with tempfile.TemporaryDirectory(prefix="meo candidate ") as tmp:
        work = Path(tmp).resolve()
        if args.group == "installation":
            data["installed_bytes"] = sum(p.stat().st_size for p in install.rglob("*") if p.is_file())
            native_dependencies(install)
            isolated_project(compiler, work, env)
            adapter = Path(run(compiler, "debug", "--adapter-path", cwd=work, env=env))
            data.update(debugger=adapter.name, debugger_sha=digest(adapter),
                        external=not adapter.is_relative_to(install))
        if args.group == "reuse":
            from tests.compiler.analysis import frontend_context as phase11_context
            cmd = ["--save", str(work / "context")]
            cmd += ["--llvm-root", str(install)] if WINDOWS else ["--sanitize"]
            out, probe, units = phase11_context.prepare_probes(argv=cmd)
            start = time.monotonic()
            log = phase11_context.check_reuse(out, probe, units)
            peaks = re.findall(r"peak (\d+) final (\d+)", log)
            if not peaks or any(final != "0" for _, final in peaks) or any((out / "temp").iterdir()):
                raise RuntimeError(log)
            data["checks"]["reuse"] = dict(peak=max(int(p[0]) for p in peaks), final=0,
                    seconds=round(time.monotonic()-start, 3), sanitized=not WINDOWS)
        keys = dict(python=sys.executable, compiler=str(compiler), cc=str(cc))
        # Allow the first subprocess setup and descriptor enumeration to initialize.
        run(sys.executable, "-B", "-c", "pass", cwd=work, env=env)
        files()
        descriptors()
        gc.collect()
        start_files = files()
        before = descriptors()
        print("Host baseline", before, flush=True)
        for name in names:
            item = "native-framework-projects" if name == "external-sdk" else name
            folder = work / name
            folder.mkdir()
            cmd = [v.format(**keys, scratch=folder) for v in entries[item]["command"]]
            if name.startswith("native-objc-") and not WINDOWS:
                cmd.append("--sanitize")
            settings = dict(env)
            if name == "external-sdk":
                settings.update(MEO_CLANG="/usr/bin/clang",
                                SDKROOT=run("/usr/bin/xcrun", "--show-sdk-path", cwd=work))
            start = time.monotonic()
            print("Running", name, flush=True)
            with subprocess.Popen(cmd, cwd=ROOT, env=settings) as child:
                status = child.wait()
            if status:
                raise subprocess.CalledProcessError(status, cmd)
            del child
            elapsed = round(time.monotonic()-start, 3)
            reports = [json.loads(p.read_bytes()) for p in folder.glob("*.json")]
            data["checks"][name] = dict(seconds=elapsed, reports=reports)
            gc.collect()
            data["checks"][name]["host_count"] = descriptors()
            print("PASS", name, elapsed, "host count", descriptors(), flush=True)
        gc.collect()
        after = descriptors()
        data["host_counts"] = [before, after]
        data["file_descriptors"] = [start_files, files()]
        if data["file_descriptors"][1] != start_files or after > before:
            raise RuntimeError(("test runner resources", data["file_descriptors"], before, after))
    check_shutdown(install)
    data["remaining_children"] = 0
    data["scratch_remaining"] = int(work.exists())
    args.report.write_text(json.dumps(data, indent=2)+"\n", encoding="utf8")


if __name__ == "__main__":
    main()
