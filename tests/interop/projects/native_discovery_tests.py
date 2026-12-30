"""Reproduce the offline Phase 15.1 header baseline with an installed toolchain."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import hashlib
import json
import os
import re
import shutil
import sys
import tempfile

from tests.interop.projects.native_discovery_inputs import verify_inputs

ROOT = TESTS.parent
RECORDS = ROOT / "tests/baselines/native"
import native_review as review


def inspect_ast(tool, prefix, entry, selected, extra):
    """Count top-level declarations, retaining the final node for each spelling."""
    path, settings = tool.header(entry)
    ast = json.loads(tool.clang("-std=c99", "-x", "c", "-fsyntax-only",
                                "-Xclang", "-ast-dump=json", *settings, path))
    pattern = re.compile(prefix + r"_[a-zA-Z][a-zA-Z0-9_]*")
    functions = {node["name"]: node for node in ast["inner"]
                 if node["kind"] == "FunctionDecl" and pattern.fullmatch(node.get("name", ""))}
    types = {name: node["type"]["qualType"] for name, node in functions.items()}
    missing = (set(selected) | set(extra)) - types.keys()
    if missing:
        raise ValueError(f"{entry}: missing functions {sorted(missing)}")

    # This diagnostic experiment neither changes inspect/generate nor emits bindings.
    comments = 0
    filtered = set()
    for name, node in functions.items():
        children = node.get("inner", [])
        params = [n for n in children if n["kind"] != "FullComment"]
        comments += len(children) != len(params)
        if review.signature(dict(node, inner=params)):
            filtered.add(name)
    return {
        "distinct_prefixed_functions": len(types),
        "signatures_with_literal_asterisk": sum("*" in sig for sig in types.values()),
        "functions_with_full_comment": comments,
        "diagnostic_experiment_only": {
            "signature_filter_applied_to_all_prefixed_declarations":
                sum(review.signature(node) is not None and
                    not any(n["kind"] == "FullComment" for n in node.get("inner", []))
                    for node in functions.values()),
            "same_filter_ignoring_full_comment_nodes": len(filtered),
            "sample_passing_after_both_changes": [name for name in selected if name in filtered],
        },
        "selected_sample": {name: types[name] for name in selected},
        "additional_functions": {name: types[name] for name in extra},
    }


def measure(tool, prefix, pin, workflow):
    entry = pin["entry"]
    manifest = (tool.root / entry).parent / "meo.toml"
    manifest.write_bytes(('[package]\nname="example"\nkind="library"\n[native]\n'
                          'defines={' + pin["defines"] + '}\n').encode())
    calls = [name for group in workflow["package"].values() for name in group]
    calls += workflow["backend"] + workflow["comparison_only"]
    if len(calls) != len(set(calls)) or set(pin["selected_sample"]) - set(calls):
        raise ValueError(f"{entry}: incomplete or duplicate workflow classification")
    extra = sorted(set(calls) - set(pin["selected_sample"]))
    result = inspect_ast(tool, prefix, entry, pin["selected_sample"], extra)
    # Release the diagnostic AST before the real inspector parses the same header.
    actual = tool.generate(entry)
    declarations = actual["declarations"]
    result["original_inspector_candidates"] = len(declarations)
    result["differences_from_windows"] = {
        key: pin[key] for key, value in result.items() if key in pin and value != pin[key]
    }
    result.update(
        upstream=pin["upstream"], input_sha256=pin["input_sha256"], entry=entry,
        defines=pin["defines"], target_inputs=len(tool.inputs),
        target_inputs_sha256=hashlib.sha256(review.encode(tool.inputs)).hexdigest(),
        unsupported_entries=len(actual["unsupported"]),
        candidate_utf8_bytes=len(("\n".join(declarations.values()) + "\n").encode()) if declarations else 0,
    )
    return result


def configured(tool, prefix, pin, saved):
    # The single-header package needs no extra root. The umbrella header
    # reaches public headers under include and implementation details under src.
    roots = ["lvgl/include"] if prefix == "lv" else []
    actual = tool.generate(pin["entry"], public_roots=roots)
    surface = actual["discovery"]
    api = surface["api"]
    expected = {**saved["selected_sample"], **saved["additional_functions"]}
    matched = {}
    for name, spelling in expected.items():
        item = api.get(name, {})
        if item.get("kind") != "FunctionDecl" or item.get("spelling") != spelling:
            raise ValueError(f"{name}: expected {spelling}, got {item.get('spelling')}")
        site = item["sites"][0]
        location = site["location"]
        if (not location["line"] or not location["column"] or not item.get("prototype") or
                surface["dependencies"][location["file"]] != "public" or
                (name not in actual["declarations"] and not item.get("reason"))):
            raise ValueError(f"{name}: incomplete discovery")
        matched[name] = dict(source=f'{location["file"]}:{location["line"]}:{location["column"]}',
                             classification=item["classification"], signature=spelling)
    prefixed = [item for key, item in api.items() if item["kind"] == "FunctionDecl"
                and re.fullmatch(prefix + r"_[a-zA-Z][a-zA-Z0-9_]*", key)]
    if len(prefixed) != saved["distinct_prefixed_functions"]:
        raise ValueError(f"{prefix}: changed public function count {len(prefixed)}")
    expected_count = saved["diagnostic_experiment_only"]["same_filter_ignoring_full_comment_nodes"]
    if len(actual["declarations"]) != expected_count:
        raise ValueError(f"{prefix}: expected {expected_count} scalar candidates")
    if prefix == "lv" and (not api["lv_init"]["sites"][0].get("documentation")
                          or not api["lv_display_set_flush_cb"]["parameters"][1].get("function")):
        raise ValueError("lost documentation or callback type")
    if prefix == "nk" and ("struct nk_rect" not in api or not
                           api["nk_edit_string"]["parameters"][-1].get("function")):
        raise ValueError("lost tag namespace or callback type")
    return dict(matched=matched, functions=len(prefixed), candidates=len(actual["declarations"]),
                layouts=sum("layout" in x for x in api.values()),
                dependencies={kind: list(surface["dependencies"].values()).count(kind)
                              for kind in ("public", "private", "system")},
                discovery_sha256=hashlib.sha256(review.encode(surface)).hexdigest())


def baseline(compiler, inputs):
    pins = json.loads((RECORDS / "windows-discovery.json").read_bytes())["packages"]
    workflows = json.loads((RECORDS / "workflows.json").read_bytes())
    verify_inputs(inputs)
    packages = {}
    with tempfile.TemporaryDirectory() as scratch:
        root = Path(scratch) / "headers"
        shutil.copytree(inputs, root)
        for prefix, count in (("nk", 14), ("lv", 17)):
            if len(pins[prefix]["selected_sample"]) != count:
                raise ValueError(f"{prefix}: expected {count} pinned signatures")
            tool = review.Review(compiler, root)
            packages[prefix] = measure(tool, prefix, pins[prefix], workflows[prefix])
            saved = json.loads((RECORDS / f"{tool.os}-headers.json").read_bytes())["packages"][prefix]
            if any(packages[prefix][k] != saved[k] for k in ("selected_sample", "additional_functions")):
                raise ValueError(f"{prefix}: active workflow differs from the 15.1 host baseline")
            packages[prefix]["configured"] = configured(tool, prefix, pins[prefix], saved)
        release = tool.home / "release.json"
        return {
            "target": tool.target, "compiler_sha256": review.digest(tool.compiler),
            "compiler_version": json.loads(release.read_bytes())["version"] if release.exists() else None,
            "clang_version": tool.clang("--version").splitlines()[0],
            "tool_sha256": tool.tools, "native_review_sha256": review.digest(Path(review.__file__)),
            "discovery_tools": {script: review.digest(ROOT / "scripts" / script)
                                for script in ("native_types.py", "native_discovery.py")},
            "packages": packages,
        }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--inputs", type=Path, required=True)
    parser.add_argument("--if-available", action="store_true", help="skip absent optional headers in the matrix")
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    if args.if_available and not args.inputs.exists():
        print("SKIP optional public headers, stage with native_discovery_inputs.py")
        return
    os.environ.pop("MEO_CLANG", None)
    report = baseline(args.compiler, args.inputs)
    review.publish(args.report, review.encode(report))
    for name, package in report["packages"].items():
        differences = package["differences_from_windows"]
        print(report["target"], name, len(package["selected_sample"]), "selected,",
              len(package["additional_functions"]), "additional,",
              package["original_inspector_candidates"], "candidates, differences:", sorted(differences))
        active = package["configured"]
        print("PASS configured", name, len(active["matched"]), "matched,", active["functions"],
              "public functions,", active["candidates"], "scalar candidates,", active["layouts"], "layouts")
        if "selected_sample" in differences or "original_inspector_candidates" in differences:
            raise ValueError(f"{name}: changed Phase 15.1 signature or inspector result, see {args.report}")


if __name__ == "__main__":
    main()
