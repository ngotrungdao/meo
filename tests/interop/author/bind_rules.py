"""Compare rule decisions through independent author CLIs in a real project."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
from copy import deepcopy
import hashlib
import json
import subprocess
import tempfile

from types import SimpleNamespace
from tests.interop.author.bind_candidate import fingerprint, require, run, flat_source, compile_probe, ROOT


def tracked(compiler, root, sanitize, *, validate=True):
    # Exercise the same decision engine without measuring a second Clang process.
    source = flat_source().replace("try { runCommand(); }", """try {
        own json.Document reportOwner = new json.Document(filesystem.readText("report.json",documentLimit),documentLimit,documentLimit,100);
        weak json.Document reportView = &reportOwner;
        if (reportOwner.child(reportOwner.root(),"contracts") != null) {
            own BindingImage image = new BindingImage();
            weak BindingImage imageView = &image;
            bindingPlan(reportView,reportOwner.root(),"vendor","public.h",imageView);
            console.writeExact(authorJson(image.rowsValue,false,documentLimit)+image.meoValue+image.headerValue+image.unitValue);
            return;
        }
        if (reportOwner.child(reportOwner.root(),"queue") != null) {
            own List<embed Option> tokensOwner = new List<embed Option>();
            weak List<embed Option> tokensView = &tokensOwner;
            string templateValue = queueTemplate(reportView,field(reportView,reportOwner.root(),"queue"),"meo_events_listen_events_",tokensView);
            own List<embed Option> encoded = new List<embed Option>();
            weak List<embed Option> encodedView = &encoded;
            for (weak Option tokenView in tokensOwner) {
                encoded.add(new Option(tokenView?.keyValue ?? throw ReviewError("missing key"),
                    quoted(tokenView?.valueData ?? throw ReviewError("missing value"))));
            }
            console.writeExact(authorJson(pairsObject(encodedView),false,documentLimit) + templateValue);
            return;
        }
        if (reportOwner.child(reportOwner.root(),"signatures") != null) { checkCallPlan(reportView,reportOwner.root()); return; }
        own json.Document choicesOwner = new json.Document(filesystem.readText("choices.json",documentLimit),documentLimit,documentLimit,100);
        weak json.Document choices = &choicesOwner;
        own List<string> namesOwner = new List<string>();
        weak List<string> namesView = &namesOwner;
        console.writeExact(authorJson(expandDirect(reportView,reportOwner.root(),choices,choicesOwner.root(),namesView),true,documentLimit));
    }""")
    source += (ROOT/"tests/interop/author/bind/calls.meo").read_text()
    (root/"author.meo").write_bytes(source.encode())
    run(compiler, "--emit-c", "author.meo", "program.c", cwd=root)
    # Both modes use the same indexed allocation ledger as native_bind_matrix.
    checks = ["-DMEO_RUNTIME_VALIDATE"] if validate else []
    probe, env = compile_probe(SimpleNamespace(compiler=compiler,root=root),"tracked",
        ROOT/"tests/memory/allocations/providers/allocation_probe.c",compiler.parent/"stdlib",sanitize,
        "-O1","-DMEO_AUTHOR_MATRIX",*checks,"-DMEO_REPORT_LIVE_BYTES","-DMEO_COUNT_ATTEMPTS",
        "-DMEO_AST_PROFILE","-DMEO_TRACK_REALLOC","-DPROCESS_ARGUMENT_PROBE","-DMEO_AUTHOR_PROBE")
    return probe, env



def verified(path, field):
    data = json.loads(path.read_bytes())
    key = data.pop(field)
    encoded = json.dumps(data, sort_keys=True, separators=(",", ":")).encode()
    require(hashlib.sha256(encoded).hexdigest() == key, field)
    return data, key


def exercise(compiler, ref, candidate, root, sanitize, *, validate=True):
    run(compiler, "create", "cli", "rules", cwd=root)
    app = root / "rules"
    run(compiler, "update", cwd=app)
    run(compiler, "build", "--locked", "--offline", cwd=app)
    (app/"VERSION").write_bytes(b"1.0\n")

    print("Tracked author:", "runtime validation" if validate else "release probe", flush=True)
    probe, env = tracked(compiler,root,sanitize,validate=validate)
    # The 30 KiB owner report took 118s with live-graph checks on Windows.
    # Replaying a full approved AST also retains its expanded contracts.
    probe_timeout = 600 if validate else 120

    def verify_live(expected, **extra):
        p = subprocess.run([probe],cwd=app,env=dict(env,**extra),capture_output=True,timeout=probe_timeout)
        if expected is not None and p.stdout and p.stdout != expected:
            i = next((i for i,(a,b) in enumerate(zip(expected,p.stdout)) if a!=b),min(len(expected),len(p.stdout)))
            raise RuntimeError((i,expected[max(0,i-40):i+70],p.stdout[max(0,i-40):i+70]))
        require(p.returncode == int(expected is None) and p.stdout == (expected or b"") and
                b"final 0" in p.stderr and b"Sanitizer" not in p.stderr and b"runtime error:" not in p.stderr,
                (p.returncode,p.stderr[-500:]))
        if expected is None:
            require(b"native review:" in p.stderr or b"MEO " in p.stderr,p.stderr)

    from tests.interop.providers import native_call_plan_tests as calls
    for rollback in ("detach",""):
        (app/"report.json").write_text(json.dumps(dict(signatures=calls.SIGNATURES,rollback=rollback)))
        verify_live(calls.calls().encode() if rollback else None)
    print("PASS private C call plan and rollback rejection",flush=True)

    from tests.interop.events import native_events_tests as events
    from tests.interop.events.native_event_queue_tests import options_v2
    from native_events import queue_template
    for version in (1,2,3):
        spec = events.decisions()["listen_events"]["events"]
        if version > 1:
            spec.update(options_v2())
        if version == 3:
            spec.update(version=3,registrations=2,byte_budget=4096)
        values = spec["identity"]+[v if isinstance(v,str) else v.get("length",v["name"]) for v in spec["fields"]]
        size = 8*(len(values)+1)
        charge = 80+size+(16+2*size)*8 if version > 1 else 0
        tokens = {}
        template = queue_template("meo_events_listen_events_",spec,values,
            spec["fields"][-1] if version > 1 else None,charge+16*(version==3),tokens)
        (app/"report.json").write_text(json.dumps(dict(queue=spec)))
        verify_live((json.dumps(tokens,sort_keys=True,separators=(",",":"))+template).encode())
    print("PASS event queue templates and substitutions v1 through v3",flush=True)

    def invoke(tool, *args, bad=False):
        p = subprocess.run([tool, "--compiler", compiler, *args], cwd=app,
                           capture_output=True, timeout=120)
        require(p.returncode == int(bad), p)
        return p.stdout

    def compare(header, functions, invalid=()):
        (app/"public.h").write_bytes(header.encode())
        before = None
        for tool in (ref, candidate):
            report = app/"report.json"
            invoke(tool, "inspect", "public.h", report, "--provider-version-file", "VERSION",
                   "--symbols", *functions)
            data, identity = verified(report, "inspection")
            require(data["tools"].pop("meo-bind")==fingerprint(tool), "binary changed")
            if before is not None and before[0] != data:
                for k, row in before[0]["discovery"]["api"].items():
                    actual = data["discovery"]["api"].get(k, {})
                    for name in set(row)|set(actual):
                        require(row.get(name)==actual.get(name), (k,name,row.get(name),actual.get(name)))
                require(False,[(key,before[0][key],data[key]) for key in data if data[key]!=before[0][key]])
            decisions = dict(schema=1, inspection=identity, rules={}, functions=functions)
            choices = app/"choices.json"
            approved = app/"approved.json"
            choices.write_text(json.dumps(decisions))
            command = ("review", report, approved, "--decisions", choices)
            out = invoke(tool,*command)
            review, _ = verified(approved, "review_id")
            require(review["decisions"]==decisions and review["contracts"]==json.loads(out), "altered review")
            current = data,out
            if before is not None:
                require(before==current,(before[1],out))
            before = current
            saved = approved.read_bytes()
            if tool == candidate:
                verify_live(out)
                if any(k in functions for k in ("open_root","listen_events","reserveSlot","ADD_ONE","sample","consult","output")):
                    from native_bindings import render
                    original = report.read_bytes()
                    files, rows = render("vendor","public.h",review["report"],review["contracts"])
                    report.write_bytes(saved)
                    verify_live(json.dumps(rows,sort_keys=True,separators=(",",":")).encode()+b"".join(files.values()))
                    report.write_bytes(original)
                if "sample" in functions:
                    verify_live(None,MEO_DENY="10")
                    verify_live(None,MEO_DENY="10",MEO_REPEAT="repeat")
                    verify_live(out)
            for mutation in invalid:
                bad = deepcopy(decisions)
                mutation(bad["functions"])
                choices.write_text(json.dumps(bad))
                invoke(tool,*command,bad=True)
                if tool == candidate and mutation == invalid[0]:
                    verify_live(None)
                require(approved.read_bytes()==saved,"replaced approval")

    call = dict(errors="none",thread="any",blocking="never")
    value = dict(kind="value")
    plain = dict(call=call,result=value,parameters=[value])
    compare("struct Pair;\nstruct Pair { int x; int y; };\n"
            "int twice(int x);\nint twice(int y);\n"
            "int legacy(int x) __attribute__((deprecated));\n"
            "int retired(void) __attribute__((unavailable));\n"
            "int tagged(int x __attribute__((unused)));\n",
            dict(twice=plain, legacy=plain, retired=dict(exclude="not on this target"), tagged=plain))
    print("PASS declaration groups and ABI attributes", flush=True)

    compare("#define ADD_ONE(n) ((n)+1)\nint formatValue(const char *fmt, ...);\n",
            dict(ADD_ONE=dict(plain,name="addOne",macro=dict(result="int",parameters=["int"])),
                 formatValue=dict(plain,parameters=[value]*3,variadic=dict(format="%d %u %.1f",arguments=["short","unsigned int","float"]))),[
            lambda f:f["formatValue"]["variadic"].update(format="%s"),
            lambda f:f["ADD_ONE"]["macro"].update(parameters=[])])
    print("PASS fixed macro and variadic calls",flush=True)
    compare("union Data { int x; float y; };\nstruct Tagged { int kind; union Data payload; };\n"
            "struct Tagged sample(int n);\nint silent(const char **message);\n",
            dict(sample=dict(call=call,result=dict(kind="tagged",tag="kind",payload="payload",member="x",equals=1),
                             parameters=[dict(kind="constant",value=-2147483648)]),
                 silent=dict(plain,parameters=[dict(kind="omit-output",nullable=True)])),[
            lambda f:f["sample"]["parameters"][0].update(value=2147483648)])
    print("PASS tagged results, checked constants and omitted output",flush=True)
    record = dict(kind="record")
    borrow = dict(kind="borrow",direction="inout",owner="caller",nullable=False)
    getters = [dict(name="readX",mode="get",parameter=0,path=["pair","x"]),
               dict(name="setCell",mode="set",parameter=0,path=["cells"]),
               dict(name="setBits",mode="set",parameter=0,path=["bits"]),
               dict(name="readCase",mode="get",parameter=0,path=["payload","number"],tag="which",equals=1)]
    compare("struct Pair { int x; int y; };\nstruct Row { struct Pair p; int a[3]; };\n"
            "union Data { int number; float decimal; };\nstruct Box { struct Pair pair; int cells[2]; unsigned int bits:3; int which; union Data payload; };\n"
            "struct Row doubleRow(struct Row r);\nint visit(struct Box *box);\nint bad(struct Box *box);\n"
            "struct Unsafe { char *text; };\nint unsafeValue(struct Unsafe input);\n",
            dict(doubleRow=dict(call=call,result=record,parameters=[record]),
                 visit=dict(call=call,result=value,parameters=[borrow],accessors=getters),
                 bad=dict(call=call,result=value,parameters=[borrow],accessors=[dict(getters[-1],tag="cells")]),
                 unsafeValue=dict(call=call,result=value,parameters=[record])))
    print("PASS records, arrays, field accessors, unions and adapter rejection",flush=True)

    from tests.interop.resources import native_resources_tests as resources
    compare((resources.FIXTURE/"vendor.h").read_text(),resources.decisions(),[
        lambda f:f["open_root"]["owner"]["fields"][1].update(parent="tip"),
        lambda f:f["transform"]["parameters"][4].update(nullable=True)])
    print("PASS owner dependencies and byte outputs",flush=True)
    from tests.interop.events import native_deferred_tests as workers
    compare((events.FIXTURE/"vendor.h").read_text(),events.decisions(),[
        lambda f:f["listen_events"]["events"].update(release="stop"),
        lambda f:f["detach_events"].update(event_for="command")])
    compare((workers.HERE/"provider.h").read_text(),workers.decisions(),[
        lambda f:f["reserveSlot"]["worker"].update(alignment=3),
        lambda f:f["reserveSlot"]["worker"].update(final_access="cancel")])
    print("PASS queued callbacks and deferred workers",flush=True)

    legacy = dict(lifetime="call",thread="caller",reentrant=False,stop=1,cleanup="before-return")
    compare("#include <stdint.h>\nint64_t notify(int64_t, int (*)(uint64_t, int64_t, int64_t *), uint64_t);\n"
            "double scaled(float, int (*)(uint64_t, float, double *), uint64_t);\n",
            dict(notify=dict(reply=legacy),scaled=dict(reply=dict(legacy,input="float32",output="float64"))),[
            lambda f:f["notify"]["reply"].update(reentrant=True)])
    print("PASS legacy and typed scalar replies",flush=True)
    from tests.interop.replies import native_ordered_reply_tests as ordered
    from tests.interop.replies import native_advanced_reply_tests as advanced
    compare((ordered.HERE/"provider.h").read_text(),ordered.decisions(),[
        lambda f:f["decide"]["reply"].update(thread="any"),
        lambda f:f["label"]["reply"]["text"].update(retain=True),
        lambda f:f["consult"]["reply"]["handles"].update(forward=True)])
    print("PASS ordered replies, weak IDs, UTF-8 and snapshots",flush=True)
    compare((advanced.HERE/"provider.h").read_text(),advanced.contracts(),[
        lambda f:f["output"]["reply"]["snapshots"].update(direction="input")])
    print("PASS bounded reply outputs and nested collections",flush=True)


if __name__ == "__main__":
    parser=argparse.ArgumentParser()
    for key in ("compiler","reference","candidate"):
        parser.add_argument("--"+key,type=Path,required=True)
    parser.add_argument("--sanitize",action="store_true")
    parser.add_argument("--release-probe", action="store_true",
                        help="compare release output with full allocation tracking, without per-operation runtime validation")
    args=parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="rule comparisons ") as temp:
        exercise(args.compiler.resolve(),args.reference.resolve(),args.candidate.resolve(),
                 Path(temp).resolve(),args.sanitize,validate=not args.release_probe)
