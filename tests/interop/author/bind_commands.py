"""Exercise the development binary against a separately selected C++ reference."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import hashlib
import os
import re
import sys
import shutil
import subprocess
import tempfile
from copy import deepcopy

from tests.interop.author.bind_candidate import require, run, fingerprint


def member(label, body, external=False):
    h = (f"{label:<16}{0:<12}{0:<6}{0:<6}{644:<8}{len(body):<10}"+chr(96)+"\n").encode()
    return h if external else h+body+(b"\n" if len(body)%2 else b"")


def indexed(label, body, thin_name=None, offset=0):
    bsd = label.startswith("_")
    width = 8 if "64" in label else 4
    def word(n):
        return n.to_bytes(width,"little" if bsd else "big")
    names = b"answer\x00sum\x00"
    paths = member("//",thin_name.encode()+b"/\n") if thin_name else b""
    first = 68+(6 if bsd else 3)*width+len(names)+len(names)%2+len(paths)
    idx = ((word(4*width)+word(0)+word(first)+word(7)+word(first)+word(len(names))) if bsd
           else (word(2)+word(first)*2))+names
    label_ref = "/0"+(":"+str(offset) if offset else "") if thin_name else "one.o/"
    return ((b"!<thin>\n" if thin_name else b"!<arch>\n")+member(label,idx)+paths+
            member(label_ref,body,bool(thin_name))),first


def archive_delivery(compiler,ref,candidate,root):
    from tests.interop.projects.native_delivery_tests import example
    from tests.interop.projects.native_project_tests import PREBUILT
    app, pkg = example(compiler,root,"prebuilt")
    run(compiler,"update",cwd=app)
    (pkg/"VERSION").write_bytes(b"1.2\n")
    (pkg/"NOTICE").write_bytes(b"sample\n")
    (root/"recipe.json").write_text(json.dumps(dict(project="addapp",assets=[],notices=["adder/NOTICE"])))
    def invoke(tool,*args,bad=False):
        p = subprocess.run([tool,"--compiler",compiler,*args],cwd=root,capture_output=True,timeout=120)
        require(p.returncode==int(bad),p)
    manifest = pkg/"meo.toml"
    original = manifest.read_text()
    if sys.platform == "darwin":
        run(compiler.parent/"llvm/bin/clang","-fPIC","-c","provider.c","-o","add.o",cwd=pkg)
        run("/usr/bin/ar","rcs","provider.a","add.o",cwd=pkg)
        manifest.write_text(original.replace(PREBUILT,"provider.a"))
        run(compiler,"update",cwd=app)
    invoke(candidate,"pin","addapp","static.json")
    invoke(candidate,"stage","addapp","static.json","release")
    folder=root/"release"
    selected=json.loads((folder/"current.json").read_bytes())
    image=folder/selected["image"]
    require(run(image/selected["program"],cwd=folder).strip()=="9" and len(list(image.iterdir()))==1,"static image")
    manifest.write_text(original.replace(PREBUILT,"fixture.a"))
    library = pkg/"fixture.a"
    report = root/"report.json"
    cmd = ("inspect","adder/add.h",report,"--delivery","recipe.json","--provider-version-file","adder/VERSION")
    inner = indexed("/",b"DATA")[0]
    for label in ("/","/SYM64/","__.SYMDEF","__.SYMDEF_64"):
        library.write_bytes(indexed(label,inner)[0])
        for tool in (ref,candidate):
            invoke(tool,*cmd)
    # Two entries refer to different offsets within the same archive.
    # Keep duplicate paths in member order while charging the file once.
    from tests.interop.projects.native_project_tests import indexed_archive
    objects = [b"ABCD", b"EFGH"]
    nested = indexed_archive(objects,[(b"answer",0),(b"sum",1)])
    (pkg/"inner.a").write_bytes(nested)
    table = member("//",b"inner.a/\n")
    names = b"answer\0sum\0"
    first = 68+12+len(names)+len(names)%2+len(table)
    index = b"".join(i.to_bytes(4,"big") for i in (2,first,first+60))+names
    headers = b"".join(member("/0:"+str(nested.index(obj)-60),obj,True) for obj in objects)
    library.write_bytes(b"!<thin>\n"+member("/",index)+table+headers)
    for tool, path in ((ref,"ref.json"),(candidate,"new.json")):
        invoke(tool,"pin","addapp",path)
        invoke(tool,*cmd)
    require((root/"new.json").read_bytes()==(root/"ref.json").read_bytes(),"nested member order")
    saved = report.read_bytes()
    for malformed in (inner[:-1],indexed("/",b"BC\xc0\xde")[0],inner[:68]+b"\xff"*4+inner[72:]):
        library.write_bytes(malformed)
        for tool, path in ((ref,"ref.json"),(candidate,"new.json")):
            invoke(tool,"pin","addapp",path)
            invoke(tool,*cmd,bad=True)
            require(report.read_bytes()==saved,"invalid delivery changed report")
        require((root/"ref.json").read_bytes()==(root/"new.json").read_bytes(),"opaque archive pin mismatch")
    print("PASS static archive inventory, delivery index widths, nested archives and rejected bitcode",flush=True)


def exercise(compiler, ref, candidate, root, probe_env=None, *, contracts_only=False):
    def invoke(tool, *args, bad=False, extra=None):
        p = subprocess.run([tool, "--compiler", compiler, *args], cwd=root, capture_output=True, timeout=120,
                           env=dict(probe_env or os.environ, **(extra or {})) if tool == candidate else None)
        require(p.returncode == int(bad), p)
        if tool == candidate and probe_env is not None:
            raw, count = re.subn(rb"peak \d+ final 0\r?\nallocation attempts \d+\r?\n", b"", p.stderr)
            require(count == 1 and b"Sanitizer" not in raw, p)
            return p.stdout, raw
        return p.stdout, p.stderr

    def compare(*args, bad=False):
        expected = invoke(ref, *args, bad=bad)
        actual = invoke(candidate, *args, bad=bad)
        require(expected == actual, (expected, actual))

    run(compiler, "create", "cli", "reader", cwd=root)
    app = root/"reader"
    run(compiler, "update", cwd=app)
    run(compiler, "run", cwd=app)
    # Compare identity-dependent output only after authenticating each binary.
    def digest(body):
        return hashlib.sha256(json.dumps(body, sort_keys=True, separators=(",",":")).encode()).hexdigest()

    def receipt(path, key):
        doc = json.loads(path.read_bytes())
        raw = dict(doc)
        identity = raw.pop(key)
        require(identity == digest(raw), (identity, digest(raw)))
        return doc

    from tests.interop.bindings.native_author_tests import HEADER, decisions, reject_cases
    (root/"labels.h").write_bytes(HEADER.encode())
    (root/"VERSION").write_bytes(b"1.2.3\n")
    previous = None
    for tool, tag in ((ref,"original"),(candidate,"rewrite")):
        report, draft, choices, approved = [root/(tag+x+".json") for x in ("label","draft","decisions","review")]
        invoke(tool,"inspect","labels.h",report,"--provider-version-file","VERSION",
               "--symbols",*decisions({"inspection":""})["functions"])
        document = receipt(report,"inspection")
        require(document["tools"]["meo-bind"]==fingerprint(tool),"invalid tool identity")
        invoke(tool,"draft",report,draft)
        proposal = json.loads(draft.read_bytes())
        valid = decisions(document)
        valid["functions"]["simple_add"]["name"] = "addNumbers"
        valid["functions"]["simple_add"]["call"]["errors"] = {"success":[0,2,-1]}
        choices.write_bytes(json.dumps(valid).encode())
        command = ("review",report,approved,"--decisions",choices)
        result = invoke(tool,*command)
        review = receipt(approved,"review_id")
        require(review["report"]==document and review["decisions"]==valid,"changed review inputs")
        require(proposal.pop("inspection")==document["inspection"],"stale draft")
        snapshot = deepcopy(document)
        snapshot.pop("inspection")
        snapshot["tools"].pop("meo-bind")
        observation = snapshot, proposal, result, review["contracts"]
        if previous is not None:
            for i,(expected,actual) in enumerate(zip(previous,observation)):
                if expected!=actual:
                    if isinstance(expected,dict):
                        for key in sorted(set(expected)|set(actual)):
                            require(actual.get(key)==expected.get(key),(i,key,expected.get(key),actual.get(key)))
                    require(False,(i,expected,actual))
        previous = observation
        if probe_env is None and tool == ref:
            original = approved.read_bytes()
            def reference_rejection(path, changed):
                choices.write_bytes(json.dumps(changed).encode())
                stdout, stderr = invoke(ref,*command,bad=True)
                require(not stdout and stderr and approved.read_bytes()==original,path)
            reject_cases(document,valid,reference_rejection)
            choices.write_bytes(json.dumps(valid).encode())
        blocked = root/"scalar-only.meo"
        blocked.write_bytes(b"previous")
        invoke(tool,"generate","labels.h",blocked,"--review",approved,bad=True)
        require(blocked.read_bytes()==b"previous","adapter emitted as scalar")
    prior = approved.read_bytes()
    def check_rejected(path, changed):
        choices.write_bytes(json.dumps(changed).encode())
        stdout, stderr = invoke(candidate,*command,bad=True)
        require(not stdout and stderr and approved.read_bytes()==prior,path)
    if probe_env is None:
        amount = reject_cases(document,valid,check_rejected)
        for key, value in (("name","save_copy"),("call",dict(errors={"success":[1,1]},blocking="never",thread="any"))):
            invalid = deepcopy(valid)
            invalid["functions"]["simple_add"][key] = value
            check_rejected(key,invalid)
        print("PASS lifetime rejection cases",amount,flush=True)
    else:
        altered = deepcopy(valid)
        altered["functions"]["close_label"]["call"]["thread"]="main"
        check_rejected("release affinity",altered)
    print("PASS ownership, callback, buffer, release and transfer contracts",flush=True)

    (root/"private.h").write_bytes(b"int internal(void);\n#define HIDDEN 9\n")
    (root/"conditional.h").write_bytes(b'#include "private.h"\n#define SCALE 3\n#if 0\nint disabled(void);\n#endif\n')
    for tool, name in ((ref,"old"),(candidate,"new")):
        invoke(tool,"inspect","conditional.h",name+"-hidden.json","--symbols","internal","HIDDEN","disabled","SCALE","absent")
    require((root/"old-hidden.json").read_bytes()==(root/"new-hidden.json").read_bytes(),"hidden declaration provenance drift")
    (root/"types.h").write_bytes(b"typedef struct { int x; unsigned char tags[3]; } Point;\n"
        b"struct Box { Point p; unsigned int bits:3; };\n"
        b"enum Color { BLUE=7, RED };\ntypedef enum Color Color;\nenum Color paint(Color next);\nint use(Point p);\n")
    for tool, stem in ((ref,"before"),(candidate,"after")):
        invoke(tool,"inspect","types.h",stem+".json","--symbols","use","Point","struct Box","enum Color","BLUE","MISSING")
    require((root/"before.json").read_bytes()==(root/"after.json").read_bytes(),"layout report drift")
    print("PASS target record layouts, typedefs, bitfields, arrays and enums", flush=True)
    if contracts_only:
        return
    from tests.interop.projects.native_delivery_tests import example
    delivery = root/"bundle"
    app2, provider = example(compiler, delivery, "shared")
    run(compiler,"update",cwd=app2)
    (provider/"VERSION").write_bytes(b"1.2\n")
    (provider/"NOTICE").write_bytes(b"sample\n")
    (delivery/"recipe.json").write_bytes(json.dumps(dict(project="addapp",assets=[],notices=["adder/NOTICE"])).encode())
    args = ("--root",delivery,"inspect","adder/add.h",delivery/"report.json",
            "--delivery","recipe.json","--provider-version-file","adder/VERSION")
    records = []
    for tool in (ref,candidate):
        invoke(tool,*args)
        record = receipt(delivery/"report.json","inspection")
        require(record["tools"].pop("meo-bind")==fingerprint(tool), "provider identity")
        record.pop("inspection")
        records.append(record)
    require(records[0]==records[1], [(k,records[0][k],records[1].get(k)) for k in records[0] if records[0][k]!=records[1].get(k)])
    require(records[0]["delivery"]["providers"] and records[0]["delivery"]["readers"], records[0])
    if probe_env is None:
        library = next(provider.glob("adder.dll" if os.name=="nt" else "libadder.*"))
        pin = delivery/"shared.json"
        invoke(candidate,"--root",delivery,"pin","addapp",pin)
        with tempfile.TemporaryDirectory(prefix="shared release ") as out:
            target = Path(out).resolve()
            stage_shared = ("--root",delivery,"stage","addapp",pin,target)
            ship = ("--ship","adder/"+library.name)
            invoke(candidate,*stage_shared,*ship)
            current = target/"current.json"
            saved = current.read_bytes()
            selected = json.loads(saved)
            image_dir = target/selected["image"]
            env = {k:v for k,v in os.environ.items() if k.upper() in ("SYSTEMROOT","WINDIR","TEMP","TMP")}
            env["PATH"] = str(target)
            if sys.platform=="linux":
                env["LD_LIBRARY_PATH"] = str(image_dir)
            require(run(image_dir/selected["program"],cwd=target,env=env).strip()=="9","shared launch failed")
            before = set(target.iterdir())
            invoke(candidate,*stage_shared,bad=True)
            invoke(candidate,*stage_shared,*ship,*ship,bad=True)
            require(current.read_bytes()==saved and set(target.iterdir())==before,"failed shipment replaced release")
    old = fingerprint(delivery/"report.json")
    (delivery/"recipe.json").write_bytes(json.dumps(dict(project="addapp",assets=["adder/notice"],notices=["adder/NOTICE"])).encode())
    invoke(candidate,*args,bad=True)
    require(fingerprint(delivery/"report.json")==old,"failed inspection replaced prior report")
    print("PASS delivery graph, shared provider, reader digests and collision rollback",flush=True)
    public = root/"plain.h"
    (root/"details").mkdir()
    detail = root/"details/inner.h"
    detail.write_bytes(b"#define OFFSET 7\n")
    text = b'#include "details/inner.h"\n#define LIMIT 42\n'+b"int sum(int left, int right);\nint answer(void);\nint unused(void);\nvoid consume(const char *s);\nint listen_event(void (*on_ready)(int));\n"
    public.write_bytes(text)
    (root/"VERSION").write_bytes(b"1.2.3\n")
    snapshots = []
    for tool, tag in ((ref,"old"), (candidate,"new")):
        report, draft, choices, approved, output = (root/(tag+x) for x in
            ("-inspection.json","-draft.json","-choices.json","-approved.json","-out.meo"))
        invoke(tool,"inspect","plain.h",report,"--provider-version-file","VERSION","--constants","LIMIT","--symbols","sum","answer","unused","consume","listen_event")
        data = receipt(report,"inspection")
        require(data["tools"]["meo-bind"] == fingerprint(tool), "binary identity")
        invoke(tool,"draft",report,draft)
        planned = json.loads(draft.read_bytes())
        require(planned["inspection"] == data["inspection"], "stale draft")
        before = draft.read_bytes()
        invoke(tool,"draft",report,draft,bad=True)
        require(draft.read_bytes()==before,"draft replaced")
        decision = deepcopy(planned)
        for item in ("consume","listen_event"):
            require(decision["functions"][item]["parameters"]==[{"kind":"?"}], decision)
            decision["functions"][item] = {"manual":"explicit native lifetime adapter"}
        decision["functions"]["unused"] = {"exclude":"not part of this library"}
        for name in ("sum","answer"):
            decision["functions"][name]["call"] = dict(blocking="never",errors="none",thread="any")
        decision["rules"] = {"local":decision["functions"]["sum"]["call"], "input":{"kind":"value"}}
        decision["functions"]["sum"]["call"] = {"use":"local","override":{"thread":"owner"},"reason":"owner dispatch"}
        decision["functions"]["sum"]["parameters"][0] = {"use":"input"}
        choices.write_bytes(json.dumps(decision).encode())
        console = invoke(tool,"review",report,approved,"--decisions",choices)
        accepted = receipt(approved,"review_id")
        require(accepted["report"]==data and accepted["decisions"]==decision, "approval changed inputs")
        invoke(tool,"generate","plain.h",output,"--review",approved)
        emitted = output.read_bytes()
        require(b"sum(" in emitted and b"answer(" in emitted and b"unused(" not in emitted, emitted)
        data.pop("inspection")
        data["tools"].pop("meo-bind")
        planned.pop("inspection")
        snapshots.append((data, planned, console, accepted["contracts"], emitted))
    require(snapshots[0]==snapshots[1],(snapshots[0],snapshots[1]))
    # Replay the foreign inspection first unchanged, then with only the
    # verified author-binary digest and its dependent identity recomputed.
    for tool, peer, local in ((ref,"new","old"),(candidate,"old","new")):
        foreign = root/(peer+"-inspection.json")
        replay = root/(peer+"-replay.json")
        invoke(tool,"draft",foreign,replay,bad=True)
        require(not replay.exists(),"foreign report replaced draft")
        body = receipt(foreign,"inspection")
        body.pop("inspection")
        body["tools"]["meo-bind"] = fingerprint(tool)
        body["inspection"] = digest(body)
        require(body==receipt(root/(local+"-inspection.json"),"inspection"),"replay drift")
        exchanged = root/(peer+"-exchanged.json")
        exchanged.write_bytes(json.dumps(body).encode())
        invoke(tool,"draft",exchanged,replay)
        require(replay.read_bytes()==(root/(local+"-draft.json")).read_bytes(),"cross-fed draft drift")
    blocked = root/"blocked.meo"
    blocked.mkdir()
    (blocked/"keep").write_bytes(emitted)
    invoke(candidate,"generate","plain.h",blocked,"--review",approved,bad=True)
    require((blocked/"keep").read_bytes()==emitted,"failed write changed previous output")
    prior = approved.read_bytes()
    invoke(candidate,"review",report,approved,"--decisions",draft,bad=True)
    require(approved.read_bytes()==prior, "draft accepted or output changed")
    for other, foreign in ((candidate,"old"), (ref,"new")):
        invoke(other,"generate","plain.h",output,"--review",root/(foreign+"-approved.json"),bad=True)
        require(output.read_bytes()==emitted,"accepted foreign review")
    altered = deepcopy(accepted)
    altered["contracts"]["sum"]["call"]["decision"]["thread"] = "main"
    del altered["review_id"]
    altered["review_id"] = digest(altered)
    (root/"edited.json").write_bytes(json.dumps(altered).encode())
    invoke(candidate,"generate","plain.h",output,"--review","edited.json",bad=True)
    detail.write_bytes(b"#define OFFSET 8\n")
    invoke(candidate,"generate","plain.h",output,"--review",approved,bad=True)
    detail.write_bytes(b"#define OFFSET 7\n")
    public.write_bytes(text+b"\n")
    invoke(candidate,"generate","plain.h",output,"--review",approved,bad=True)
    require(output.read_bytes()==emitted,"stale or forged generation overwrote previous file")
    print("PASS scalar discovery, review, generation, stale and altered approvals",flush=True)
    report = dict(inputs={"one":"a"}, declarations={"make":"new","drop":"delete"},
                  discovery=dict(requested=[], api={"make":1,"drop":2}, entry="h", public_roots=[],
                                 include_dirs=[], defines={}, standard="c99"), provider=dict(version="1"))
    old = dict(report=report, contracts={"drop":dict(exclude="why"),
               "make":dict(result=dict(decision=dict(kind="owned",release="drop")),parameters=[]),
               "event":dict(event_for="make"),"wrap":dict(owner=dict(fields=[dict(factory="make")]))})
    changed = deepcopy(old)
    changed["contracts"]["drop"]["exclude"] = "manual"
    def diff(a,b):
        for name, document in (("a.json",a),("b.json",b)):
            (root/name).write_bytes(json.dumps(document).encode())
        compare("review-diff","a.json","b.json")
    diff(old, old)
    diff(old, changed)
    changed["report"]["inputs"] = {"two":"x"}
    changed["report"]["discovery"]["requested"] = ["drop","new"]
    changed["report"]["target"] = "linux"
    changed["report"]["provider"]["version"] = "2"
    diff(old, changed)
    diff(changed["report"], report)
    print("PASS review changes",flush=True)
    def exchange():
        invoke(ref,"pin","reader","ref.json")
        invoke(candidate,"pin","reader","new.json")
        before, after = [(root/name).read_bytes() for name in ("ref.json","new.json")]
        require(before == after, (before[:1300],after[:1300]))
        invoke(ref,"verify","reader","new.json")
        invoke(candidate,"verify","reader","ref.json")
    exchange()
    original_pin = json.loads((root/"ref.json").read_bytes())
    incomplete = deepcopy(original_pin)
    incomplete["inputs"].pop(next(iter(incomplete["inputs"])))
    (root/"incomplete.json").write_bytes(json.dumps(incomplete).encode())
    compare("verify","reader","incomplete.json",bad=True)
    relocated = root/"relocated"
    shutil.copytree(app,relocated/"reader")
    compare("--root",relocated,"verify","reader",root/"ref.json")
    original_pin.pop("selection")
    (root/"legacy.json").write_bytes(json.dumps(original_pin).encode())
    compare("verify","reader","legacy.json")
    original_pin["inputs"]["unused"] = "missing"
    (root/"legacy.json").write_bytes(json.dumps(original_pin).encode())
    compare("verify","reader","legacy.json",bad=True)
    invoke(candidate,"build","reader","ref.json")
    program = app/"build"/("reader"+compiler.suffix)
    with tempfile.TemporaryDirectory(prefix="outside author ") as delivery:
        dest = Path(delivery).resolve()
        stage = ("stage","reader","ref.json",dest)
        invoke(candidate,*stage)
        pointer = dest/"current.json"
        previous = pointer.read_bytes()
        image = json.loads(previous)
        staged = dest/image["image"]/image["program"]
        require(fingerprint(staged)==fingerprint(program),"stage binary mismatch")
        run(staged,cwd=dest)
        before_files = set(dest.iterdir())
        for hook in ("MEO_BIND_INTERRUPT_IMAGE","MEO_BIND_INTERRUPT_PUBLICATION"):
            invoke(candidate,*stage,bad=True,extra={hook:"1"})
            require(set(dest.iterdir())==before_files and pointer.read_bytes()==previous, list(dest.iterdir()))
        invoke(candidate,*stage,"--ship","reader/meo.toml",bad=True)
        require(set(dest.iterdir())==before_files and pointer.read_bytes()==previous,"invalid shipment changed release")
        invoke(candidate,*stage)
        require(pointer.read_bytes()!=previous and staged.exists(),"retry or prior image lost")
        print("PASS staged launch, two interruptions, invalid shipment, retry",flush=True)
    original = fingerprint(program)
    main = app/"src/reader/main.meo"
    source_bytes = main.read_bytes()
    main.write_bytes(b"module reader; void main() { unknownCall(); }\n")
    _, error = invoke(candidate,"build","reader","ref.json",bad=True)
    require(b"main.meo" in error and b"unknownCall" in error and fingerprint(program)==original, error)
    main.write_bytes(source_bytes)
    with (app/"meo.toml").open("ab") as f:
        f.write(b"\n# changed\n")
    compare("verify","reader","ref.json",bad=True)
    invoke(candidate,"build","reader","ref.json",bad=True)
    require(fingerprint(program)==original,"changed binary")
    print("PASS pin exchange, build and drift",flush=True)
    pkg = root/"meter"
    pkg.mkdir()
    (pkg/"meo.toml").write_text('[package]\nname="meter"\nkind="library"\n[native]\nsource="meter.h"\nunits=["meter.c"]\n')
    (pkg/"meter.h").write_text('#include "detail.h"\nint answer(void);\n#define BIAS 42\n')
    (pkg/"detail.h").write_text('#define INNER 23\n')
    (pkg/"meter.c").write_text('#include "meter.h"\nint answer(void){return INNER;}\n')
    with (app/"meo.toml").open("ab") as f:
        f.write(b'[dependencies]\nmeter={path="../meter"}\n')
    exchange()
    manifest = pkg/"meo.toml"
    prior_manifest = manifest.read_bytes()
    prior_pin = (root/"new.json").read_bytes()
    for extra in (b'[dependencies]\nreader={path="../reader"}\n',b'[native.platform.invalid]\nframeworks=["unexpected"]\n'):
        manifest.write_bytes(prior_manifest+extra)
        invoke(candidate,"pin","reader","new.json",bad=True)
        require((root/"new.json").read_bytes()==prior_pin,"cycle or unsupported selection changed pin")
    manifest.write_bytes(prior_manifest)
    (pkg/"detail.h").write_text('#define INNER 24\n')
    compare("verify","reader","ref.json",bad=True)
    print("PASS native graph and transitive drift",flush=True)
    # The fixture contains metadata only. The driver owns target/link validation.
    pkg_manifest = pkg/"meo.toml"
    with pkg_manifest.open("ab") as out:
        out.write(b'libraries=["fixture.a"]\n')
    archive = pkg/"fixture.a"
    obj = b"DATA"
    inner, entry = indexed("/",obj)
    for label in ("/","/SYM64/","__.SYMDEF","__.SYMDEF_64"):
        archive.write_bytes(indexed(label,inner)[0])
        exchange()
    (pkg/"child.a").write_bytes(inner)
    archive.write_bytes(indexed("/",obj,"child.a",entry)[0])
    exchange()
    (pkg/"child.a").write_bytes(indexed("/",b"EDIT")[0])
    compare("verify","reader","ref.json",bad=True)
    (pkg/"one.o").write_bytes(obj)
    archive.write_bytes(indexed("/SYM64/",obj,"one.o")[0])
    exchange()
    saved = (root/"new.json").read_bytes()
    for invalid in (indexed("/",obj,"../escape")[0],
                    indexed("/",obj,"child.a",entry+2)[0],b"!<thin>\n"+inner[8:68]+b"\xff"*4+inner[72:]):
        archive.write_bytes(invalid)
        invoke(candidate,"pin","reader","new.json",bad=True)
        require(saved==(root/"new.json").read_bytes(),"partial pin")
    print("PASS archive indexes, nested and thin members, input drift and malformed archives",flush=True)
    header = pkg/"values.h"
    source = "#define LIMIT 18446744073709551615ULL\n#define LOW (-9223372036854775807LL - 1LL)\nenum Vals { ITEM=23 };\n"
    header.write_text(source)
    invoke(ref,"inspect","meter/values.h","values.json","--constants","LOW","LIMIT","ITEM")
    invoke(candidate,"inspect","meter/values.h","candidate-values.json","--constants","LOW","LIMIT","ITEM")
    require((root/"values.json").read_bytes()==(root/"candidate-values.json").read_bytes(),"measured report drift")
    command = ("verify-constants","meter/values.h","values.json")
    for flag, ext in (("--assertions",".h"),("--finals",".meo")):
        for tool, stem in ((ref,"expected"),(candidate,"actual")):
            invoke(tool,*command,flag,stem+ext)
        expected = (root/("expected"+ext)).read_bytes()
        require(expected == (root/("actual"+ext)).read_bytes(), expected)
    compare(*command,"--finals","actual.meo",bad=True)
    compare(*command,"--finals","unused.meo","--assertions","actual.h",bad=True)
    run(compiler,"create","cli","values",cwd=root)
    consumer = root/"values"
    (consumer/"src/values/main.meo").write_bytes(b"module values;\nimport std.console { print };\n"+expected+b"\nvoid main(){ print(v_ITEM); }\n")
    run(compiler,"update",cwd=consumer)
    run(compiler,"build","--locked","--offline",cwd=consumer)
    require(run(compiler,"run",cwd=consumer).strip()=="23",expected)
    before = fingerprint(root/"actual.h")
    header.write_text(source.replace("23","24"))
    compare(*command,"--assertions","actual.h",bad=True)
    require(fingerprint(root/"actual.h")==before and (root/"actual.meo").read_bytes()==expected,"lost output")
    print("PASS constants and locked consumer",flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--archives-only",action="store_true")
    for name in ("compiler","reference","candidate"):
        parser.add_argument("--"+name, type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="author migration ") as folder:
        selected = args.compiler.resolve(),args.reference.resolve(),args.candidate.resolve()
        root = Path(folder).resolve()
        archive_delivery(*selected,root/"archives")
        if not args.archives_only:
            exercise(*selected,root)
