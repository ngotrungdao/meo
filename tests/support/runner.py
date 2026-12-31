"""Select inventory commands and run each one serially from the repository root."""
import argparse
import json
from pathlib import Path
import platform
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[2]
INVENTORY = ROOT / "tests/test_inventory.json"


def load_entries():
    from .catalogue import load_catalogue
    return load_catalogue(INVENTORY, ROOT)


def select(entries, words, tier=None, ids=(), *, listing=False):
    tiers = {e["tier"] for e in entries}
    if words and words[0] in tiers:
        if tier and tier != words[0]:
            raise ValueError("conflicting tiers")
        tier, words = words[0], words[1:]
    unknown = set(ids) - {e["id"] for e in entries}
    if unknown:
        raise ValueError("unknown command: " + ", ".join(sorted(unknown)))
    if not ids:
        tier = tier or "quick"
        if tier == "manual" and not listing:
            raise ValueError("manual commands require --id")
    selected = [e for e in entries if (not ids or e["id"] in ids)
                and (not tier or e["tier"] == tier)
                and set(words).issubset(e["topics"])
                and (listing or ids or not e.get("gate"))]
    if not selected:
        raise ValueError("no commands match those topics, IDs and tier")
    if not listing:
        keys = {row["id"] for row in selected}
        if keys.intersection({"effect-diagnostics", "resolved-program"}) and "context-leaks" not in keys:
            raise ValueError("also select --id context-leaks to build the compiler probe")
    return selected


def unsupported(entry):
    targets = entry["targets"]
    host = {"Darwin": "macOS"}.get(platform.system(), platform.system())
    if "host" in targets or host in targets:
        return False
    if any(t.startswith("Android ") for t in targets):
        return False  # Cross compilation uses the platform harness's SDK checks.
    return not (host == "macOS" and platform.machine() == "arm64" and "macOS arm64" in targets)


def execute(entries, values, evidence):
    """Record the first failure before returning. Never retry a failed child."""
    evidence.mkdir(parents=True, exist_ok=True)
    report = {e["id"]: {"status": "unrun"} for e in entries}
    summary = evidence / "results.json"
    scratch = Path(values["scratch"])
    scratch.mkdir(parents=True, exist_ok=True)
    for entry in entries:
        key = entry["id"]
        command = [arg.format(**values) for arg in entry["command"]]
        # Nested Python suites share the test package bootstrap. Keep raw
        # scripts and external tools on their documented interfaces.
        if command[0] == values["python"]:
            index = 2 if command[1] == "-B" else 1
            script = Path(command[index])
            if len(script.parts) > 2 and script.parts[0] == "tests" and script.suffix == ".py":
                command[index:index + 1] = ["-m", ".".join(script.with_suffix("").parts)]
        start = time.monotonic()
        print("RUN", key, flush=True)
        try:
            if unsupported(entry):
                raise OSError("unsupported host for " + key)
            result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True,
                                    errors="replace")
            out, err, code = result.stdout, result.stderr, result.returncode
        except OSError as exc:
            out, err, code = "", str(exc), 1
        print(out, end="")
        print(err, end="", file=sys.stderr)
        if "ALARM" in out or "ALARM" in err:
            code = code or 1
        status = "failed" if code else "passed"
        if not code and out.strip().startswith("SKIP") and "PASS" not in out:
            status, code = "skipped", 1
        if unsupported(entry):
            status = "unsupported"
        report[key] = dict(status=status, command=command, returncode=code,
                           seconds=round(time.monotonic() - start, 3),
                           skips=[s for s in out.splitlines() if s.startswith("SKIP ")])
        summary.write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
        if code:
            log = evidence / "first-failure.log"
            log.write_text(json.dumps(dict(id=key, command=command, returncode=code,
                                            stdout=out, stderr=err, expected=entry["expected"]),
                                      indent=2) + "\n", encoding="utf8")
            print(f"FAIL {key} (exit {code}); evidence retained at {log}", file=sys.stderr)
            return code
        print("PASS", key, flush=True)
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("topics", nargs="*", help="optional tier then subject tags")
    parser.add_argument("--tier")
    parser.add_argument("--id", action="append", default=[])
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--compiler", type=Path)
    parser.add_argument("--cc", type=Path)
    parser.add_argument("--evidence", type=Path,
                        default=Path(tempfile.gettempdir()) / "meo-test-evidence")
    parser.add_argument("--vsix", type=Path)
    parser.add_argument("--code", type=Path)
    parser.add_argument("--allow", action="append", default=[], choices=["stress", "live-tcp", "historical", "review"])
    args = parser.parse_args(argv)
    catalog = load_entries()
    try:
        entries = (catalog if args.list and not (args.id or args.topics or args.tier)
                   else select(catalog, args.topics, args.tier, args.id, listing=args.list))
    except ValueError as exc:
        parser.error(str(exc))
    if args.list:
        for e in entries:
            note = "unsupported host" if unsupported(e) else e.get("gate", "")
            print(" | ".join([e["id"], e["cost"], e["subsystem"], e["expected"],
                              " ".join(e["topics"]), ", ".join(e["prerequisites"]),
                              " ".join(e["command"]), note]))
        return 0
    for e in entries:
        gate = e.get("gate")
        if gate and gate not in args.allow:
            parser.error(f"{e['id']} requires --allow {gate}")
        if gate == "historical" and (not args.compiler or len(entries) != 1):
            parser.error("select one historical command and specify its --compiler explicitly")
    win = sys.platform == "win32"
    compiler = (args.compiler or ROOT / "dist" / ("meo.exe" if win else "meo")).resolve()
    cc = args.cc or (compiler.parent / "llvm/bin/clang.exe" if win else Path("/usr/bin/clang"))
    values = dict(python=sys.executable, root=str(ROOT), compiler=str(compiler),
                  cc=str(cc.resolve()), install=str(compiler.parent),
                  stdlib=str(compiler.parent / "stdlib"), dist=str(ROOT / "dist"),
                  scratch=str(args.evidence.resolve() / "scratch"))
    if any(e["tier"] == "editor" for e in entries):
        if not args.code or not args.vsix:
            parser.error("editor tier needs --code and --vsix")
        values.update(code=str(args.code.resolve()), vsix=str(args.vsix.resolve()))
    if any(e["tier"] == "engine" for e in entries):
        values["lldb"] = subprocess.check_output(
            [values["compiler"], "debug", "--adapter-path"], text=True).strip()
    return execute(entries, values, args.evidence)
