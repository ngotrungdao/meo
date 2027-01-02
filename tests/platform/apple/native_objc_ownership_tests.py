"""15.2F.D. Compare generated MRC ownership with the independent badge control."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
from copy import deepcopy
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

from tests.interop.projects.native_delivery_tests import ROOT, TOOL, WINDOWS, run
from tests.platform.apple.native_objc_binding_tests import LIB, MAC, consume, digest, inventory, put
from tests.platform.apple.native_objc_project_tests import EXPECTED as BADGE

FIX = ROOT / "tests/platform/apple/objc152fd"
FIELDS = ("objects owners pools buffers retains releases transfers made destroyed pool_entries "
          "nested calls injected close_order reuse busy").split()


def author(compiler, root, work):
    def command(*args, error=None):
        run(sys.executable, "-B", TOOL, "--compiler", compiler, "--root", root, *args, cwd=work, error=error)
    draft = work / "draft.json"
    command("inspect-objc", "config.json", draft)
    signed = json.loads(draft.read_bytes())
    rows = signed["inventory"]["declarations"]
    methods = {r["name"]: r for r in rows if "receiver" in r}
    expected = {"newTicket:": "acquire", "initWithNumber:": "initialize", "alias": "retain",
                "temporary:": "retain", "accept:": "consume", "copyTicket": "copy",
                "bytes": "snapshot", "length": "extent"}
    if ({k: r["operation"] for k, r in methods.items() if "operation" in r} != expected
            or {k for k, r in methods.items() if r["blockers"]} !=
               {"copyInvalid", "unclassified", "newspaper", "other"}
            or methods["alias"]["lifetime"]["result"] != "borrowed"
            or methods["temporary:"]["lifetime"]["result"] != "autoreleased"
            or not methods["initWithNumber:"]["lifetime"]["consumes_self"]
            or methods["newspaper"]["lifetime"]["family"] is not None
            or "conflicting result ownership" not in methods["copyInvalid"]["blockers"]
            or methods["accept:"]["lifetime"]["consumed"] != [0]):
        raise RuntimeError([(k, r["blockers"], r["lifetime"]) for k, r in methods.items()])
    for decision in signed["decisions"]:
        row = rows[decision["id"]]
        decision.update(action="exclude" if row["blockers"] else "bind",
                        reason="unreviewed lifetime" if row["blockers"] else "sealed, synchronous, no callbacks")
    dest = work / "outputs"
    review = work / "review.json"
    args = ["generate-objc", "config.json", dest, "--review", review]
    if not MAC:
        args.append("--portable-control")
    put(review, json.dumps(signed))
    command(*args)
    current = dest / "current.json"
    saved = current.read_bytes()
    for key, error, edit in (
            ("copyInvalid", "conflicting result ownership", lambda d: d.update(action="bind")),
            ("unclassified", "unknown result lifetime", lambda d: d.update(action="bind")),
            ("alias", "explicit mb_retain_", lambda d: d.update(binding="mb_invisible")),
            ("alias", "changed parameter", lambda d: d["contract"]["result"].update(release="none")),
            ("accept:", "changed parameter", lambda d: d["contract"]["parameters"][0].update(ownership="borrow")),
            ("length", "both snapshot selectors", lambda d: d.update(action="exclude"))):
        changed = deepcopy(signed)
        edit(next(d for d in changed["decisions"] if d["id"] == methods[key]["id"]))
        put(review, json.dumps(changed))
        command(*args, error=error)
    config = signed["inventory"]["settings"]
    config["owners"]["DemoTicket"]["release"] = "free"
    put(root / "bad.json", json.dumps(config))
    command("inspect-objc", "bad.json", work / "bad-draft.json", error="unknown release contract")
    if current.read_bytes() != saved or list(dest.glob(".stage-*")):
        raise RuntimeError("rejection changed published generation")
    print("PASS lifetime classification and seven rejected reviews/configurations", flush=True)
    return dest / json.loads(saved)["image"] / "tokens"


def compile_client(compiler, pkg, folder, name, flags=(), fixture=FIX):
    exe = folder / (name + compiler.suffix)
    if WINDOWS:
        from tests.support.test_support import build_windows_executable
        build_windows_executable(compiler, exe, [fixture / (name + ".c"), folder / LIB], folder,
                                 include_dirs=[folder, pkg, fixture.parent], extra_flags=list(flags))
    else:
        link = [LIB] if MAC else [LIB, "-Wl,-rpath,$ORIGIN"]
        run("/usr/bin/clang", "-std=c17", "-I", folder, "-I", pkg, "-I", fixture.parent, *flags,
            fixture / (name + ".c"), *link, "-pthread", "-lm", "-o", exe, cwd=folder)
    return exe


def instrument(pkg, root, folder, fixture, implementation, expected, apple_flags=(), extra=()):
    unit = pkg.parent / "author/bindings.m"
    sources = ["-x", "c", unit]
    if MAC:
        sources = ["-arch", "arm64", "-mmacosx-version-min=11.0", "-fno-objc-arc",
                   "-fobjc-exceptions", "-fblocks", *apple_flags, root / implementation, inventory.SUPPORT / "dispatch.m",
                   unit, "-framework", "Foundation"]
    run("/usr/bin/clang", "-std=c17", "-I", pkg, "-I", root, "-I", inventory.SUPPORT, "-DMB_BUILD", *extra, "-fsanitize=address,undefined",
        "-fno-sanitize-recover=all", "-fno-omit-frame-pointer", fixture / "client.c", *sources,
        "-o", "sanitized", cwd=folder)
    check = subprocess.run([folder / "sanitized"], cwd=folder, text=True, capture_output=True, timeout=25,
                           env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0" if MAC else "detect_leaks=1"))
    if check.returncode or check.stderr or check.stdout != expected:
        raise RuntimeError(check)


def native(compiler, pkg, root, folder, sanitize):
    exe = compile_client(compiler, pkg, folder, "client")
    p = subprocess.run([exe], cwd=folder, text=True, capture_output=True, timeout=20)
    if p.returncode or p.stderr:
        raise RuntimeError(p)
    sites, *counts = map(int, p.stdout.split())
    ledger = dict(zip(FIELDS, counts))
    if (sites != 27 or ledger["retains"] != 6 or ledger["transfers"] != (3 if MAC else 2)
            or ledger["releases"] != 17 or ledger["made"] != ledger["destroyed"]
            or ledger["made"] != (34 if MAC else 32) or ledger["pool_entries"] != (41 if MAC else 37)):
        raise RuntimeError((sites, ledger))
    if sanitize:
        instrument(pkg, root, folder, FIX, "ticket.m", p.stdout)
    print("PASS C caller and", sites, "native failures", ledger, flush=True)
    return dict(sites=sites, ledger=ledger)


def managed(compiler, pkg, folder):
    module = pkg / "src/tokens"
    source = "\n".join((module / name).read_text() for name in ("main.meo", "bindings.meo"))
    put(folder / "test.meo", source.replace("module tokens;", "").replace("public ", "") +
        "\n" + (FIX / "probe.meo").read_text())
    run(compiler, "--emit-c", "--c-header", pkg / "bindings.h", "--native-lib", folder / LIB,
        "test.meo", "program.c", cwd=folder)
    before = digest(folder / "program.c")
    for invalid, message in (
            ("void take(weak NativeResource<mb_release_DemoTicket> itemView) { unsafe { "
             "mb_DemoTicket_c_accept_(transfer itemView); } } void main() {}", "cannot transfer"),
            ("void main() { unsafe { own NativeResource srcOwner = new NativeResource(null, mb_release_DemoTicket); "
             "mb_DemoTicket_c_newTicket_(1, srcOwner); mb_DemoTicket_c_accept_(srcOwner); } }",
             "requires explicit transfer")):
        put(folder / "reject.meo", (module / "bindings.meo").read_text().replace("module tokens;", "") + invalid)
        run(compiler, "--emit-c", "--c-header", pkg / "bindings.h", "--native-lib", folder / LIB,
            "reject.meo", "program.c", cwd=folder, error=message)
        if digest(folder / "program.c") != before:
            raise RuntimeError("rejected transfer changed previous output")
    exe = compile_client(compiler, pkg, folder, "probe",
                         ["-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS"])

    def observe(mode, *args, out="", errors=0, fatal="", order=None):
        p = subprocess.run([exe, *args], cwd=folder, capture_output=True, text=True, timeout=20,
                           env=dict(os.environ, MEO_TICKET_TRIAL=str(mode)))
        counts = re.search(r"^ledger ([\d -]+)$", p.stderr, re.M)
        if (p.stdout.strip() != out or not re.search(r"^peak \d+ final 0$", p.stderr, re.M)
                or p.stderr.count("MEO native resource release failed") != errors
                or not counts or p.returncode != int(bool(fatal)) or not re.search(fatal, p.stderr)):
            raise RuntimeError(p)
        ledger = dict(zip(FIELDS, map(int, counts[1].split())))
        if (any(ledger[key] for key in ("objects", "owners", "buffers", "pools", "busy"))
                or (order is not None and ledger["close_order"] != order)
                or (mode == 6 and ledger["reuse"] != 2)):
            raise RuntimeError(p)
        return p.stderr, ledger
    normal, balance = observe(0, "count")
    sites = int(re.search(r"^allocation attempts (\d+)$", normal, re.M)[1])
    if (not 0 < sites <= 64 or balance["retains"] != 2 or balance["transfers"] != 2
            or balance["made"] != 13 or balance["destroyed"] != 13 or balance["nested"] != 1
            or balance["releases"] != 9 or balance["pool_entries"] != 19):
        raise RuntimeError((sites, balance))
    for i in range(1, sites + 1):
        observe(0, str(i), "repeat", fatal=r"MEO (object allocation|string allocation|exception storage|weak handle acquisition failed|out of memory|native .*allocation)")
    cases = {}
    for i, (name, output, message) in enumerate([
            ("return", "", ""), ("throw", "77", ""), ("cancel", "cancelled", ""),
            ("parent", "", "MEO native resource has live dependents"),
            ("replace", "", "MEO native view invalid"), ("reuse", "", "MEO native view invalid"),
            ("explicit", "-13\ntrue", "")], 1):
        _, ledger = observe(i, out=output, errors=2 if i <= 4 else 1 if i < 7 else 0,
                            fatal=message, order=21 if i <= 4 else 5)
        if ledger["releases"] != (2 if i <= 4 else 1):
            raise RuntimeError(ledger)
        cases[name] = ledger["close_order"]
    print("PASS", sites, "managed allocation failures, zero live tracked bytes", balance, cases, flush=True)
    return dict(sites=sites, ledger=balance, final_bytes=0, release_order=cases)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    if WINDOWS and args.sanitize:
        parser.error("sanitizers require POSIX")
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="meo objc owners ") as temp:
        work = Path(temp).resolve()
        root = work / "author"
        shutil.copytree(FIX, root)
        pkg = author(compiler, root, work)
        folder = work / "ledger"
        folder.mkdir()
        shutil.copyfile(pkg / LIB, folder / LIB)
        result = dict(host=sys.platform, compiler=digest(compiler), library=digest(pkg / LIB),
                      native=native(compiler, pkg, root, folder, args.sanitize),
                      managed=managed(compiler, pkg, folder))
        if args.sanitize:
            result["sanitizers"] = "ASan, UBSan" if MAC else "ASan, UBSan, LSan"
        clean = work / "consumer"
        clean.mkdir()
        result.update(consume(compiler, pkg, clean, FIX, BADGE.splitlines()[0] + "\n8\n0"))
    if args.report:
        put(args.report, json.dumps(result, indent=2) + "\n")


if __name__ == "__main__":
    main()
