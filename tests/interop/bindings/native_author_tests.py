"""Review lifetimes on real public headers and run a small independent package."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

from tests.support.native import require
import argparse
from copy import deepcopy
import json
import os
import shutil
import sys
import tempfile

from tests.interop.projects.native_delivery_tests import TOOL, example, published, put, run
from tests.interop.projects.native_discovery_inputs import verify_inputs
from tests.interop.projects.native_project_tests import EXTERN

ROOT = TESTS.parent
from native_contracts import expand, draft_decisions


HEADER = """#ifndef TEST_LABEL_H
#define TEST_LABEL_H
typedef struct TestLabel { char *owned; const char *text; } TestLabel;
int simple_add(int a, int b);
void save_copy(TestLabel *label, const char *text);
void save_static(TestLabel *label, const char *text);
int exercise_label(const char *text);
TestLabel *open_label(void);
int create_label(TestLabel **out);
int close_label(TestLabel *label);
int take_label(TestLabel *label);
const char *read_label(TestLabel *label);
void write_buffer(unsigned char *buffer, unsigned int size);
typedef void (*Notice)(int code);
void subscribe_label(TestLabel *label, Notice notify);
void unselected(void);
#endif
"""
VOID = dict(kind="void")
VALUE = dict(kind="value")
HANDLE = dict(kind="borrow", direction="inout", owner="caller", nullable=False)
TEXT = dict(kind="buffer", direction="in", units="utf8", capacity="nul", nullable=False,
            storage="temporary", retention="copy", owner="caller", release="return")
STABLE = dict(use="text", reason="provider keeps the address until label destruction",
              override=dict(retention="retain", storage="stable", parent=0, release="parent-close"))
CALL = dict(errors="none", blocking="never", thread="any")


def binding(result, *params, errors="none"):
    return dict(call=dict(CALL, errors=errors), result=result, parameters=list(params))


def setters(report, copy, retain):
    functions = {name: dict(call=dict(use="ui"), result=VOID, parameters=[dict(use="label"), spec])
                 for name, spec in ((copy, dict(use="text")), (retain, STABLE))}
    return dict(schema=1, inspection=report["inspection"],
                rules=dict(ui=dict(CALL, thread="main"), text=TEXT, label=HANDLE), functions=functions)


def decisions(report):
    data = setters(report, "save_copy", "save_static")
    owned = dict(kind="owned", nullable=True, release="close_label")
    data["functions"].update(
        simple_add=binding(VALUE, VALUE, VALUE),
        exercise_label=binding(VALUE, dict(use="text"), errors="zero"),
        open_label=binding(dict(owned, transfer="nonnull"), errors="null"),
        create_label=binding(VALUE, dict(owned, transfer="zero"), errors="nonzero"),
        close_label=binding(VALUE, dict(kind="release", nullable=False), errors="nonzero"),
        take_label=binding(VALUE, dict(kind="take", nullable=False, transfer="zero",
                                       release="close_label"), errors="nonzero"),
        read_label=binding(dict(kind="borrow", owner="parent", parent=0, nullable=True,
                                expiry="next-call"), HANDLE),
        write_buffer=binding(VOID, dict(kind="buffer", nullable=False, direction="out", owner="caller",
                                        units="bytes", capacity=dict(parameter=1), retention="borrow",
                                        storage="scoped", release="return"), VALUE),
        subscribe_label=binding(VOID, HANDLE, dict(kind="callback", lifetime="registered", parent=0,
                                                    nullable=False, delivery="queued", thread="foreign",
                                                    release="unregister-and-drain")),
        unselected=dict(exclude="unsupported control outside the package API"))
    return data


def reject_cases(report, valid, check_cli=None):
    cases = [
        ("schema", True, "schema 1"),
        ("inspection", "old", "different inspection"),
        ("rules.label.owner", "unknown", "caller"),
        ("rules.ui.blocking", "unknown", "blocking"),
        ("rules.ui.thread", "unrestricted", "thread"),
        ("rules.text.direction", "out", "const pointee"),
        ("rules.text.nullable", 0, "boolean nullable"),
        ("rules.text.units", "pixels", "units"),
        ("rules.text.retention", "borrow", "temporary"),
        ("rules.text.retention", "retain", "stable storage"),
        ("rules.text.storage", "guess", "scoped storage"),
        ("functions.simple_add.result.kind", "void", "value"),
        ("functions.simple_add.parameters", [VALUE], "ordered parameter"),
        ("functions.save_copy.parameters.1.use", "missing", "unknown rule"),
        ("functions.save_copy.parameters.1.owner", "caller", "conflicting fields"),
        ("functions.save_static.parameters.1.reason", "", "reason"),
        ("functions.save_static.parameters.1.override.parent", 1, "parent"),
        ("functions.save_static.parameters.1.override.storage", "temporary", "stable storage"),
        ("functions.save_static.parameters.1.override.release", "return", "parent-close"),
        ("functions.open_label.result.release", "no_close", "reviewed release"),
        ("functions.open_label.result.nullable", False, "nullable result"),
        ("functions.close_label.call.thread", "main", "incompatible thread"),
        ("functions.open_label.result.transfer", "always", "nonnull"),
        ("functions.open_label.call.errors", "zero", "predicate"),
        ("functions.close_label.call.errors", "none", "nonzero error"),
        ("functions.create_label.parameters.0.transfer", "true", "predicate"),
        ("functions.take_label.parameters.0.transfer", "nonnull", "predicate"),
        ("functions.read_label.result.expiry", "forever", "expiry"),
        ("functions.write_buffer.parameters.0.capacity.parameter", 0, "integer value"),
        ("functions.subscribe_label.parameters.1.delivery", "direct", "queued"),
        ("functions.subscribe_label.parameters.1.release", "unregister", "unregister-and-drain"),
        ("functions.subscribe_label.parameters.1.lifetime", "unknown", "lifetime"),
        ("functions.unselected.exclude", "TODO", "reason"),
    ]
    for path, value, diagnostic in cases:
        changed = deepcopy(valid)
        target = changed
        *steps, last = path.split(".")
        for step in steps:
            target = target[int(step) if step.isdigit() else step]
        target[last] = value
        if check_cli is not None:
            check_cli(path, changed)
        try:
            expand(report, changed)
        except ValueError as error:
            require(diagnostic in str(error), (path, str(error)))
        else:
            raise RuntimeError("accepted invalid contract " + path)
    return len(cases)


def check(compiler, work):
    root = work / "packages"
    app, pkg = example(compiler, root, "unit")

    def tool(*args, error=None):
        return run(sys.executable, "-B", TOOL, "--root", root, "--compiler", compiler,
                   *args, error=error, cwd=work)

    put(pkg / "VERSION", "1.0\n")
    put(pkg / "add.h", HEADER)
    put(pkg / "add.c", (ROOT / "tests/interop/providers/native/native_review_lifetime.c").read_text())
    report, choices, review, output = [work / name for name in
                                       ("api.json", "choices.json", "review.json", "fragment.meo")]
    inspect = ("inspect", "adder/add.h", report, "--provider-version-file", "adder/VERSION",
               "--symbols", *decisions({"inspection": ""})["functions"])
    tool(*inspect)
    data = json.loads(report.read_bytes())
    selected = decisions(data)
    draft = draft_decisions(data)
    require(draft == draft_decisions(data), "non-deterministic draft")
    tool("draft", report, choices)
    require(json.loads(choices.read_bytes()) == draft, "reference draft")
    tool("draft", report, choices, error="cannot create draft, choose a new output path"
         if os.environ.get("MEO_TEST_AUTHOR") else "exists")
    proposals = draft["functions"]
    require(proposals["simple_add"]["parameters"] == [VALUE, VALUE] and
            proposals["open_label"]["result"] == {"kind": "?"} and
            proposals["subscribe_label"]["parameters"][1] == {"kind": "?"}, proposals)
    try:
        expand(data, draft)
    except ValueError:
        pass
    else:
        raise RuntimeError("unresolved draft approved")
    proposals["simple_add"]["call"] = CALL
    require(proposals["simple_add"] == selected["functions"]["simple_add"], proposals)
    count = reject_cases(data, selected)
    put(choices, json.dumps(selected))
    preview = ("review", report, review, "--decisions", choices)
    shown = json.loads(tool(*preview))
    require(shown == json.loads(review.read_bytes())["contracts"] and
            shown["save_static"]["parameters"][1]["decision"]["storage"] == "stable" and
            "release" in shown["save_static"]["parameters"][1]["overridden"] and
            shown["save_copy"]["parameters"][1]["decision"]["storage"] == "temporary", shown)
    full = review.read_bytes()
    changed = deepcopy(selected)
    changed["functions"]["close_label"]["call"]["blocking"] = "may-block"
    put(choices, json.dumps(changed))
    alternate = work / "alternate.json"
    tool("review", report, alternate, "--decisions", choices)
    delta = json.loads(tool("review-diff", review, alternate))
    require(delta["changed_contracts"] == ["close_label"] and
            delta["affected"] == ["close_label", "create_label", "open_label", "take_label"], delta)
    put(choices, json.dumps(selected))
    tool(*preview)
    require(full == review.read_bytes(), "non-deterministic expanded review")
    broken = deepcopy(selected)
    del broken["functions"]["save_static"]
    put(choices, json.dumps(broken))
    tool(*preview, error="adder/add.h:6:")
    put(choices, '{"schema":1,"schema":2}')
    tool(*preview, error="duplicate field")
    require(full == review.read_bytes(), "invalid decision replaced prior review")
    generate = ("generate", "adder/add.h", output, "--review", review)
    put(output, "before review\n")
    tool(*generate, error="requires an adapter")
    require(output.read_text() == "before review\n", "partial generation")

    # This project hand-binds its pointer control. Only simple_add is generated.
    scalar = deepcopy(selected)
    scalar["rules"] = {}
    for name in scalar["functions"]:
        if name != "simple_add":
            scalar["functions"][name] = dict(exclude="separate manual control")
    put(choices, json.dumps(scalar))
    tool(*preview)
    approved = review.read_bytes()
    tool(*generate)
    original = output.read_bytes()
    source = pkg / "src/adder/main.meo"
    put(source, source.read_text().replace(EXTERN, output.read_text() +
        'extern "C" c_int exercise_label(cstring textValue2);\n').replace(
        "return simple_add", 'if (exercise_label("temporary") != 1) { return 0; } return simple_add'))
    run(compiler, "update", cwd=app)
    run(compiler, "build", cwd=app)
    require(run(compiler, "run", cwd=app) == "9", "copy or stable lifetime failed")
    before = published(app)
    old = work / "old.json"
    old.write_bytes(full)
    diff = json.loads(tool("review-diff", old, review))
    require("save_static" in diff["changed_contracts"] and "simple_add" not in diff["affected"], diff)

    tampered = json.loads(approved)
    tampered["contracts"]["simple_add"]["call"]["decision"]["thread"] = "main"
    put(review, json.dumps(tampered))
    tool(*generate, error="expanded contracts changed")
    put(review, json.dumps(dict(report=data, ownership="values", retention="none", release="none",
                                errors="none", blocking="no")))
    tool(*generate, error="run review first")
    review.write_bytes(approved)
    for field in ("target", "tools", "clang"):
        stale = json.loads(approved)
        stale["report"][field] = "changed"
        put(review, json.dumps(stale))
        tool(*generate, error="affected contracts")
    review.write_bytes(approved)
    put(pkg / "VERSION", "2.0\n")
    tool(*generate, error="provider")
    tool(*inspect)
    delta = json.loads(tool("review-diff", review, report))
    require(delta["provider_versions"] == ["1.0", "2.0"] and
            sorted(scalar["functions"]) == delta["affected"], delta)
    tool(*preview, error="different inspection")
    put(pkg / "VERSION", "1.0\n")
    put(pkg / "add.h", HEADER.replace("simple_add(int a, int b", "simple_add(long a,int b"))
    tool(*inspect)
    delta = json.loads(tool("review-diff", review, report))
    require(delta["changed_declarations"] == ["simple_add"] and "adder/add.h" in delta["changed_inputs"], delta)
    tool(*generate, error="adder/add.h")
    require(approved == review.read_bytes() and output.read_bytes() == original and published(app) == before,
            "stale input replaced approved review, generated fragment or application")
    put(pkg / "add.h", HEADER)
    tool(*generate)
    require(output.read_bytes() == original, "repair did not reproduce the approved scalar binding")
    if sys.platform == "linux":
        caller = pkg / "caller.c"
        put(caller, '#include "add.h"\nint main(void) { return exercise_label("temporary") != 1; }\n')
        run("/usr/bin/clang", "-std=c99", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
            "-g", "add.c", "caller.c", "-o", "checked", cwd=pkg)
        run(pkg / "checked", env=dict(os.environ, ASAN_OPTIONS="detect_leaks=1"), cwd=pkg)
        print("PASS standalone copy and retention control under ASan, UBSan and leak detection")
    print("PASS", data["target"], count, "invalid contracts, lifetime control, review diff and stale rollback")


def labels(compiler, work, inputs):
    verify_inputs(inputs)
    root = work / "headers"
    shutil.copytree(inputs, root)
    pin = json.loads((ROOT / "tests/baselines/native/windows-discovery.json").read_bytes())["packages"]["lv"]
    put(root / "lvgl/meo.toml", '[package]\nname="example"\nkind="library"\n[native]\n'
        'defines={' + pin["defines"] + '}\n')
    put(root / "lvgl/VERSION", "9.6.1\n")
    report, choices, output = (work / name for name in ("labels.json", "rules.json", "review.json"))
    names = ("lv_label_set_text", "lv_label_set_text_static")
    prefix = (sys.executable, "-B", TOOL, "--root", root, "--compiler", compiler)
    run(*prefix, "inspect", pin["entry"], report, "--provider-version-file", "lvgl/VERSION",
        "--public-root", "lvgl/include", "--symbols", *names, cwd=work)
    data = json.loads(report.read_bytes())
    selected = setters(data, *names)
    put(choices, json.dumps(selected))
    result = json.loads(run(*prefix, "review", report, output, "--decisions", choices, cwd=work))
    copy, retain = (result[name] for name in names)
    require(copy["signature"] == retain["signature"] == pin["selected_sample"][names[0]]
            and copy["parameters"][1]["decision"]["storage"] == "temporary"
            and retain["parameters"][1]["decision"]["storage"] == "stable", result)
    invalid = deepcopy(selected)
    invalid["functions"][names[1]]["parameters"][1]["override"]["storage"] = "temporary"
    try:
        expand(data, invalid)
    except ValueError as error:
        require(names[1] in str(error) and "stable storage" in str(error), str(error))
    else:
        raise RuntimeError("accepted a retained temporary")
    print("PASS", data["target"], "LVGL 9.6.1, identical signatures, copy and retention reviewed separately")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--inputs", type=Path, help="also check staged Phase 15.1 public headers")
    parser.add_argument("--if-available", action="store_true", help="skip only absent optional headers")
    args = parser.parse_args()
    os.environ.pop("MEO_CLANG", None)
    with tempfile.TemporaryDirectory(prefix="native author ") as folder:
        work = Path(folder).resolve()
        binary = args.compiler.resolve(strict=True)
        check(binary, work)
        if args.inputs and args.if_available and not args.inputs.exists():
            print("SKIP optional LVGL labels, stage with native_discovery_inputs.py")
        elif args.inputs:
            labels(binary, work, args.inputs.resolve(strict=True))
