"""Author review receipts and upgrade diagnostics. Never used by meo build."""
import hashlib
import json
from pathlib import Path
import re

from native_bindings import preview
from native_contracts import expand, fields, require, selection


def read_document(path):
    def unique(pairs):
        result = {}
        for key, value in pairs:
            require(key not in result, f"{path}: duplicate field {key}")
            result[key] = value
        return result

    data = json.loads(path.read_bytes(), object_pairs_hook=unique)
    require(isinstance(data, dict), f"{path}: expected a JSON object")
    return data


def fingerprint(data):
    canonical = json.dumps(data, sort_keys=True, separators=(",", ":"), allow_nan=False)
    return hashlib.sha256(canonical.encode()).hexdigest()


def pin(tool, report, version_file, digest):
    require(not Path(version_file).is_absolute(), "expected workspace-relative version file")
    path = (tool.root / version_file).resolve(strict=True)
    require(path.is_relative_to(tool.header_package) and path.is_file() and path.stat().st_size <= 512,
            "expected a package-local provider version file of at most 512 bytes")
    raw = path.read_bytes()
    version = raw.decode("utf8").strip()
    require(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._+/-]{0,127}", version)
            and version.lower() not in ("unknown", "latest", "todo"), "expected one explicit provider version")
    report["provider"] = dict(path=path.relative_to(tool.root).as_posix(), version=version,
                              sha256=hashlib.sha256(raw).hexdigest())
    if 'delivery' not in report:
        tool.pin_provider_units()
    scripts = ("native_events.py", "native_events.c.in", "native_event_fifo.c.in",
               "native_event_queue.c.in", "native_event_registry.c.in", "native_event_owner.c.in",
               "native_resources.py", "native_package.py", "native_records.py",
               "native_workers.py", "native_worker.c.in",
               "native_bindings.py", "native_calls.py", "native_review.py", "native_author.py", "native_contracts.py",
               "native_discovery.py", "native_types.py", "embed_basic.py")
    if "delivery" in report:
        scripts += ("archive_input.py", "native_delivery.py", "native_providers.py")
    report["tools"] = dict(compiler=digest(tool.compiler), clang=tool.clang("--version").splitlines()[0],
                           scripts={name: digest(Path(__file__).with_name(name)) for name in scripts})
    report["inspection"] = fingerprint(report)


def changes(before, after):
    """Include indirect effects. A typedef or a macro can change without an ABI spelling change."""
    old, new = before.get("report", before), after.get("report", after)
    inputs = sorted(k for k in old["inputs"].keys() | new["inputs"].keys()
                    if old["inputs"].get(k) != new["inputs"].get(k))
    scope = [k for k in ("target", "clang", "tools", "provider", "constants", "delivery") if old.get(k) != new.get(k)]
    left, right = old["discovery"], new["discovery"]
    scope += [k for k in ("entry", "public_roots", "include_dirs", "defines", "standard")
              if left[k] != right[k]]
    previous, current = selection(old), selection(new)
    selected = previous | current
    direct = sorted(name for name in selected if left["api"].get(name) != right["api"].get(name)
                    or (name in previous) != (name in current))
    edited = []
    if "contracts" in before and "contracts" in after:
        edited = sorted(name for name in selected if before["contracts"].get(name) != after["contracts"].get(name))
    affected = set(selected) if fingerprint(old) != fingerprint(new) else set(edited)
    # A changed destructor contract also affects its factories and transfer sites.
    for document in (before, after):
        for name, contract in document.get("contracts", {}).items():
            if "parameters" not in contract:
                continue
            for item in [contract["result"], *contract["parameters"]]:
                spec = item["decision"]
                if spec["kind"] in ("owned", "take") and spec["release"] in edited:
                    affected.add(name)
    for document in (before, after):
        for name, contract in document.get("contracts", {}).items():
            if "event_for" in contract and contract["event_for"] in affected:
                affected.add(name)
            if "owner" in contract and any(field["factory"] in affected
                                           for field in contract["owner"]["fields"]):
                affected.add(name)
    return dict(changed_inputs=inputs, changed_context=scope, changed_declarations=direct,
                changed_contracts=edited, affected=sorted(affected),
                provider_versions=[data.get("provider", {}).get("version") for data in (old, new)])


def replay(tool, report, name=None):
    require(isinstance(report, dict) and "inspection" in report and "provider" in report,
            "inspect with --provider-version-file before author review")
    config = report["discovery"]
    fresh = tool.generate(name or config["entry"], list(report.get("constants", {})),
                          config["public_roots"], list(config["requested"]), report["provider"]["path"],
                          report.get("delivery", {}).get("config"))
    if fingerprint(report) != fingerprint(fresh):
        raise ValueError("inspection changed, review affected contracts again: " +
                         json.dumps(changes(report, fresh), sort_keys=True))
    return fresh


def review_document(tool, report, decisions):
    fresh = replay(tool, report)
    result = dict(schema=1, report=fresh, decisions=decisions, contracts=preview(fresh, expand(fresh, decisions)))
    result["review_id"] = fingerprint(result)
    return result


def validated(tool, name, approved):
    require("review_id" in approved, "run review first, the old header-wide answers are insufficient")
    fields(approved, ("schema", "report", "decisions", "contracts", "review_id"))
    require(type(approved["schema"]) is int and approved["schema"] == 1, "expected review schema 1")
    report = replay(tool, approved["report"], name)
    contracts = preview(report, expand(report, approved["decisions"]))
    require(fingerprint(contracts) == fingerprint(approved["contracts"]), "expanded contracts changed")
    require(approved["review_id"] == fingerprint({k: v for k, v in approved.items() if k != "review_id"}),
            "approved review changed")
    return report, contracts


def generate(tool, name, approved):
    report, contracts = validated(tool, name, approved)
    lines = []
    for symbol, entry in contracts.items():
        if "exclude" in entry or "manual" in entry:
            continue
        require(entry.get("scalar_candidate") and "name" not in entry and entry["binding"]["outcome"] == "direct binding",
                f"{entry['source']}: {symbol}: reviewed contract requires an adapter, cannot emit scalar binding")
        lines.append(report["declarations"][symbol])
    require(lines, "no reviewed scalar declarations")
    return ("\n".join(lines) + "\n").encode()
