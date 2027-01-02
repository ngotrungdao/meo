"""15.2F.E. Compare native delegate dispatch and replacement against direct calls."""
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
from tests.platform.apple.native_objc_binding_tests import LIB, MAC, consume, digest, put
from tests.platform.apple.native_objc_ownership_tests import compile_client, instrument

FIX = ROOT / "tests/platform/apple/objc152fe"
FIELDS = ("made destroyed delegates deallocations observers retained queued delivered suppressed "
          "optional_present optional_absent reused detached owners pools attempts").split()
EXPECTED = "7\n17\n-20\n42\n0"


def author(compiler, root, work):
    def command(*args, error=None):
        run(sys.executable, "-B", TOOL, "--compiler", compiler, "--root", root, *args, cwd=work, error=error)
    draft = work / "draft.json"
    command("inspect-objc", "config.json", draft)
    signed = json.loads(draft.read_bytes())
    rows = signed["inventory"]["declarations"]
    methods = [r for r in rows if "receiver" in r]
    projected = [r for r in methods if "inheritance" in r]
    if (len(projected) != 10 or [r["name"] for r in projected if r["inheritance"]["override"]] != ["score"]
            or [r["required"] for r in methods if "required" in r] != [True, False]
            or len([r for r in methods if not r["blockers"]]) != 16):
        raise RuntimeError([(r["name"], r["blockers"]) for r in methods])
    for decision in signed["decisions"]:
        row = rows[decision["id"]]
        decision.update(action="exclude" if row["blockers"] else "bind",
                        reason="leaf projection only" if row["blockers"] else "synchronous, native-only")
    dest = work / "outputs"
    review = work / "review.json"
    args = ["generate-objc", "config.json", dest, "--review", review]
    if not MAC:
        args.append("--portable-control")
    put(review, json.dumps(signed))
    command(*args)
    current = dest / "current.json"
    saved = current.read_bytes()
    image = dest / json.loads(saved)["image"]
    native = (image / "author/bindings.m").read_text()
    mapping = json.loads((image / "author/map.json").read_bytes())
    if len(mapping) != 16:
        raise RuntimeError("incomplete delegate source map")
    for name, entry in mapping.items():
        row = rows[entry["id"]]
        if entry["source"] != row["span"] or name not in native.splitlines()[entry["native_line"] - 1]:
            raise RuntimeError(("incorrect inherited or delegate mapping", name, entry))
    if (native.count("mb_bind_inherited(") != 10 or native.count("@implementation") != 2
            or native.count("- (int)approval") != 1 or "NativeCallback" in native):
        raise RuntimeError("unexpected generated dispatch surface")
    for selector, error, change in (
            ("install:", "changed parameter", lambda d: d["contract"]["delegate"].update(retention="unknown")),
            ("remove:", "both delegate operations", lambda d: d.update(action="exclude")),
            ("badgeChanged:", "sealed interface", lambda d: d.update(action="bind")),
            ("score", "changed parameter", lambda d: d["contract"].pop("inheritance"))):
        changed = deepcopy(signed)
        change(next(d for d in changed["decisions"] if rows[d["id"]]["name"] == selector
                    and rows[d["id"]]["owner"] in ("WeakPanel", "MEOListener")))
        put(review, json.dumps(changed))
        command(*args, error=error)
    bad = deepcopy(signed["inventory"]["settings"])
    bad["owners"]["StrongPanel"]["delegate"]["retention"] = "unknown"
    put(root / "bad.json", json.dumps(bad))
    command("inspect-objc", "bad.json", work / "invalid.json", error="unsupported delegate contract")
    header = root / "panel.h"
    original = header.read_text()
    for old, new, error in (
            ("@optional", "@required", "unverified required/optional"),
            ("- (void)badgeChanged:(long)value;", "", "expected one required notification"),
            ("(int)approval", "(long)approval", "unsupported protocol method"),
            ("(long)score;\n- (int)install:", "(int)score;\n- (int)install:", "incompatible override"),
            ("WeakPanel : PanelBase", "WeakPanel : NSObject", "reviewed superclass")):
        if old not in original:
            raise RuntimeError(old)
        put(header, original.replace(old, new))
        command("inspect-objc", "config.json", work / "invalid.json", error=error)
    put(header, original)
    if current.read_bytes() != saved or list(dest.glob(".stage-*")):
        raise RuntimeError("rejection changed published generation")
    print("PASS 10 inherited/overridden methods, two delegate classes, ten contract rejections", flush=True)
    return image / "panels"


def native(compiler, pkg, root, folder, sanitize):
    exe = compile_client(compiler, pkg, folder, "client", fixture=FIX)
    p = subprocess.run([exe], cwd=folder, text=True, capture_output=True, timeout=20)
    if p.returncode or p.stderr:
        raise RuntimeError(p)
    if sanitize:
        instrument(pkg, root, folder, FIX, "panel.m", p.stdout, ["-fobjc-weak"])
    counts = list(map(int, p.stdout.split()))
    if len(counts) != 3 * len(FIELDS):
        raise RuntimeError(p)
    ref, generated, total = [dict(zip(FIELDS, counts[i:i+16])) for i in range(0, 48, 16)]
    if ref != generated or ref["optional_absent"] != 3 or ref["optional_present"] != 3 or total["reused"] != 5:
        raise RuntimeError((ref, generated, total))
    print("PASS native reference and generated counts match, including stale deliveries", total, flush=True)
    return dict(reference=ref, generated=generated, total=total)


def managed(compiler, pkg, folder):
    module = pkg / "src/panels"
    bindings = (module / "bindings.meo").read_text().replace("module panels;", "")
    source = (module / "main.meo").read_text().replace("module panels;", "").replace("public ", "")
    put(folder / "test.meo", source + "\n" + bindings + "\n" + (FIX / "probe.meo").read_text())
    cmd = [compiler, "--emit-c", "--c-header", pkg / "bindings.h", "--native-lib", folder / LIB]
    run(*cmd, "test.meo", "program.c", cwd=folder)
    before = digest(folder / "program.c")
    put(folder / "reject.meo", bindings + """
void main() { unsafe {
    own NativeResource itemOwner = new NativeResource(null, mb_release_WeakPanel);
    mb_WeakPanel_c_newWithValue_(3, itemOwner);
    mb_StrongPanel_i_score(itemOwner);
} }""")
    run(*cmd, "reject.meo", "program.c", cwd=folder, error="identical native pointee type")
    if digest(folder / "program.c") != before:
        raise RuntimeError("wrong receiver changed previous output")
    exe = compile_client(compiler, pkg, folder, "probe",
                         ["-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS"], FIX)

    def observe(mode, *args, out="", fatal=""):
        p = subprocess.run([exe, *args], cwd=folder, capture_output=True, text=True, timeout=20,
                           env=dict(os.environ, MEO_PANEL_MODE=str(mode)))
        counts = re.search(r"^ledger ([\d -]+)$", p.stderr, re.M)
        if (p.stdout.strip() != out or not re.search(r"^peak \d+ final 0$", p.stderr, re.M)
                or "release failed" in p.stderr or not counts or p.returncode != int(bool(fatal))
                or not re.search(fatal, p.stderr)):
            raise RuntimeError(p)
        ledger = dict(zip(FIELDS, map(int, counts[1].split())))
        if (ledger["made"] != ledger["destroyed"] or ledger["delegates"] != ledger["deallocations"]
                or any(ledger[key] for key in ("owners", "observers", "retained", "pools", "queued"))):
            raise RuntimeError(p)
        return p.stderr, ledger
    normal, balance = observe(0, "count")
    sites = int(re.search(r"^allocation attempts (\d+)$", normal, re.M)[1])
    if not 0 < sites <= 64 or balance["delivered"] != 3 or balance["detached"] != 5:
        raise RuntimeError((sites, balance))
    for i in range(1, sites + 1):
        observe(0, str(i), "repeat", fatal=r"MEO (object allocation|string allocation|exception storage|weak handle acquisition failed|out of memory|native .*allocation)")
    _, cancel = observe(1, out="cancelled")
    _, fatal = observe(2, fatal="MEO native resource is closed")
    if cancel["detached"] != 1 or fatal["detached"] != 1:
        raise RuntimeError((cancel, fatal))
    print("PASS", sites, "allocation failures, throw, fatal and cancellation, zero live bytes", flush=True)
    return dict(sites=sites, final_bytes=0, normal=balance, cancel=cancel, fatal=fatal)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    if WINDOWS and args.sanitize:
        parser.error("sanitizers require POSIX")
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="meo objc panels ") as temp:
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
        result.update(consume(compiler, pkg, clean, FIX, EXPECTED))
    if args.report:
        put(args.report, json.dumps(result, indent=2) + "\n")


if __name__ == "__main__":
    main()
