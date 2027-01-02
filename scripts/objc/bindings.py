"""Generate explicitly approved scalar and owned Objective-C bindings."""
import os
import re
import shutil
import tempfile
from pathlib import Path

from . import blocks, delegates, ownership
from .inventory import MAC, WINDOWS, SUPPORT, Profile, encoded, load, local, run, sha

LIB = "bindings.dll" if WINDOWS else "libbindings.dylib" if MAC else "libbindings.so"
TYPES = {"int": ("int", "c_int", "first"), "long": ("int64_t", "int64", "number"),
         "long long": ("int64_t", "int64", "number"), "float": ("float", "float32", "factor"),
         "double": ("double", "float64", "multiplier")}


def proposal(row):
    def value(t):
        return dict(type=t["spelling"], ownership="value" if t["canonical"] in
                    (*TYPES, "void", "_Bool") else "unresolved", retention="none", release="none")
    draft = dict(id=row["id"], action="review", reason="", binding=row["suggested"],
                contract=dict(receiver="borrow during call" if row["receiver"] == "instance" else "runtime class",
                              parameters=[dict(value(p["type"]), name=p["name"]) for p in row["parameters"]],
                              result=value(row["result"]), thread="main", errors="status",
                              blocking=False, adapter=row["shape"] if not row["blockers"] else None))
    return blocks.contract(row, delegates.contract(row, ownership.contract(row, draft)))


def decide(report, signed):
    if report != signed.get("inventory"):
        raise ValueError("stale Objective-C review: headers, annotations, inputs or target changed")
    methods = {r["id"]: r for r in report["declarations"] if "receiver" in r}
    pending = signed.get("decisions")
    if not isinstance(pending, list) or any(not isinstance(d, dict) or type(d.get("id")) != int for d in pending):
        raise ValueError("missing Objective-C decisions")
    choices = {d["id"]: d for d in pending}
    if len(choices) != len(pending) or choices.keys() != methods.keys():
        raise ValueError("missing, extra or duplicate Objective-C decision")
    selected, names = [], set()
    for key, row in methods.items():
        decision = choices[key]
        span = row["span"]
        site = "{}:{}:{} {}".format(span["file"], *span["start"], row["name"])
        if (not isinstance(decision.get("reason"), str) or not decision["reason"].strip()
                or decision.get("action") not in ("exclude", "bind")):
            raise ValueError(f"{site}: explicit decision and reason required")
        if decision["action"] == "exclude":
            continue
        if row["blockers"]:
            raise ValueError(f"{site}: " + ", ".join(row["blockers"]))
        if decision.get("contract") != proposal(row)["contract"]:
            raise ValueError(f"{site}: incomplete or changed parameter, result or adapter contract")
        name = decision.get("binding")
        if not isinstance(name, str) or not re.fullmatch(r"mb_[A-Za-z][A-Za-z0-9_]*", name):
            raise ValueError(f"{site}: use a non-keyword mb_ binding name")
        if row.get("operation") == "retain" and not name.startswith("mb_retain_"):
            raise ValueError(f"{site}: explicit mb_retain_ name required")
        if name in names or name.startswith("mb_release_") or name in ("mb_free_bytes", "mb_byte_count"):
            raise ValueError(f"{site}: ambiguous binding {name}, choose distinct names")
        names.add(name)
        selected.append((row, name))
    if not selected:
        raise ValueError("no approved Objective-C bindings")
    for owner in report["settings"].get("owners", {}):
        ops = {r.get("operation") for r, _ in selected if r["owner"] == owner}
        if ("snapshot" in ops) != ("extent" in ops):
            raise ValueError(f"{owner}: review both snapshot selectors")
        if ops and not ops.intersection(("initialize", "acquire", "retain")):
            raise ValueError(f"{owner}: missing owner acquisition")
    delegates.validate(selected, report["settings"].get("owners", {}))
    return selected


def render(spec, selected):
    header = ['#pragma once', '#include <stdint.h>', '#include "support.h"',
              'struct MbAnswer { int status; int64_t integer; double real; };',
              '#if defined(_WIN32) && defined(MB_BUILD)', '#define MB_API __declspec(dllexport)',
              '#elif defined(MB_BUILD)', '#define MB_API __attribute__((visibility("default")))',
              '#else', '#define MB_API', '#endif']
    meo = [f'module {spec["module"]};', '', 'extern "C" struct MbAnswer {',
           '    c_int statusValue as "status";', '    int64 integerValue as "integer";',
           '    float64 realValue as "real";', '}']
    native = [f'#import "{name}"' for name in spec["headers"]]
    native.extend(['#include "bindings.h"', '#include "dispatch.h"'])
    managed = bool(spec.get("owners") or spec.get("blocks"))
    if managed:
        native = ['#ifdef __OBJC__', *native, '#else', '#include "bindings.h"', '#endif']
        ownership.declare(header, meo, native, spec, selected)
    mapping = {}
    for row, name in selected:
        owner, selector = row["owner"], row["name"]
        mapping[name] = dict(id=row["id"], source=row["span"], meo_line=len(meo)+1,
                             header_line=len(header)+1, native_line=len(native)+1)
        if "block" in row:
            blocks.render(row, name, header, meo, native)
            continue
        if "delegate" in row:
            delegates.render(row, name, header, meo, native)
            continue
        if row.get("operation"):
            if row["operation"] == "extent":
                mapping[name] = dict(id=row["id"], source=row["span"], companion=True)
            else:
                ownership.render(row, name, header, meo, native)
            continue
        if managed:
            native.append('#ifdef __OBJC__')
            mapping[name]["native_line"] += 1
        instance = row["receiver"] == "instance"
        kind = "MD_INSTANCE" if instance else "MD_CLASS_METHOD"
        arguments = ["void *session"] if instance else []
        meo_args = ["nativeresource sessionValue"] if instance else []
        if row.get("managed_receiver"):
            arguments = [f"struct MbOwner_{owner} *session"]
            meo_args = [f"c_inout MbOwner_{owner} sessionValue"]
        inputs = [".shape = " + row["shape"]]
        for i, param in enumerate(row["parameters"]):
            c, meo_type, field = TYPES[param["type"]["canonical"]]
            arguments.append(f"{c} a{i}")
            meo_args.append(f"{meo_type} argValue{i}")
            inputs.append(f".{field} = a{i}")
        proto = f'MB_API struct MbAnswer {name}({", ".join(arguments) or "void"})'
        if instance and not row.get("managed_receiver"):
            mapping[name]["native_line"] += 1
            native.append(f'extern void *mb_borrow_{owner}(void *);')
        receiver = f"session ? mb_borrow_{owner}(session) : NULL" if instance else "(void *)entry.cls"
        if row.get("managed_receiver"):
            receiver = "session ? (void *)session->object : NULL"
        header.append(proto + ";")
        meo.append(f'extern "C" MbAnswer {name}({", ".join(meo_args)});')
        if "inheritance" in row:
            base = row["inheritance"]["superclass"]
            bind = f'mb_bind_inherited(&entry, "{owner}", "{base}", request)'
        else:
            bind = f'md_bind(&entry, "{owner}", request)'
        native.extend([proto + " {",
            "    MDEntry entry;",
            f'    MDRequest request = {{"{selector}", {kind}, {row["shape"]}, MD_FIXED_SCALAR}};',
            f"    int status = {bind};",
            "    if (status) return (struct MbAnswer){.status = status};",
            "    MDOutput value = {0};",
            "    @autoreleasepool {",
            "        @try {",
            f"            void *receiver = {receiver};",
            f'            MDInput args = {{{", ".join(inputs)}}};',
            "            status = md_send(&entry, receiver, args, &value);",
            "        } @catch (...) { status = MD_EXCEPTION; }",
            "    }",
            "    if (status) return (struct MbAnswer){.status = status};",
            "    return (struct MbAnswer){0, value.integer, value.real};",
            "}"])
        if managed:
            native.append('#endif')
    return ["\n".join(lines) + "\n" for lines in (header, meo, native)], mapping


def generate(profile, report, signed, work, image):
    spec, root = profile.spec, profile.root
    selected = decide(report, signed)
    (header, meo, native), mapping = render(spec, selected)
    pkg = image / spec["module"]
    module = pkg / "src" / spec["module"]
    module.mkdir(parents=True)
    folder = image / "author"
    folder.mkdir()
    if spec.get("owners") or spec.get("blocks"):
        for file in ("owners.h", "snapshot.inc", "dispatch.h", "delegates.h", "blocks.h"):
            shutil.copyfile(SUPPORT / file, folder / file)
    (folder / "bindings.m").write_bytes(native.encode())
    (folder / "review.json").write_bytes(encoded(signed))
    (folder / "map.json").write_bytes(encoded(mapping))
    shutil.copyfile(local(root, spec["wrapper"]), module / "main.meo")
    shutil.copyfile(local(root, spec["support"]), pkg / "support.h")
    (module / "bindings.meo").write_bytes(meo.encode())
    (pkg / "bindings.h").write_bytes(header.encode())
    (pkg / "meo.toml").write_bytes((
        f'[package]\nname="{spec["module"]}"\nkind="library"\n'
        f'[native]\nheaders=["bindings.h"]\nlibraries=["{LIB}"]\n').encode())
    flags = ["-Werror", "-Wall", "-Wextra", *profile.options, "-I", pkg]
    if MAC:
        sources = [*profile.flags, "-fvisibility=hidden", "-I", SUPPORT, "-dynamiclib",
                   "-install_name", "@loader_path/" + LIB, folder / "bindings.m", SUPPORT / "dispatch.m",
                   local(root, spec["implementation"]), "-framework", "Foundation"]
        for framework in spec.get("frameworks", []):
            sources.extend(["-framework", framework])
    else:
        # The portable fixture is an explicit, independent C control. Never load target objects here.
        from_home = profile.compiler.parent
        linker = (["--no-default-config", "--target=x86_64-w64-windows-gnu",
                   "--sysroot=" + str(from_home / "mingw"), "-rtlib=libgcc",
                   "--ld-path=" + str(profile.cc.parent / "ld.lld.exe"),
                   "-Xlinker", "--out-implib=" + str(work / "bindings.lib")] if WINDOWS else
                  ["-fPIC", "-Wl,-soname," + LIB])
        if "control" not in spec:
            raise ValueError("portable generation requires a C control")
        control = local(root, spec["control"])
        unit = ["-x", "c", folder / "bindings.m"] if spec.get("owners") or spec.get("blocks") else [control]
        sources = ["-std=c17", *linker, "-shared", *unit]
    run(root, [profile.cc, *flags, *sources, "-o", pkg / LIB])
    # Type-check the author's wrapper and link every approved symbol, including
    # bindings that the real consumer may not use. Never execute the provider.
    validate(profile, image, selected)
    if Profile(profile.compiler, root, profile.config).inspect() != report:
        raise ValueError("Objective-C inputs changed during generation")


def validate(profile, image, selected):
    # A C link check requires real definitions even for unused bindings.
    work = image.parent
    pkg = image / profile.spec["module"]
    probe = work / "verify.c"
    lines = ['#include "bindings.h"']
    symbols = [name for row, name in selected if row.get("operation") != "extent"]
    symbols.extend(name + "_stop" for row, name in selected if row.get("block", {}).get("kind") in ("once", "repeated"))
    if len(symbols) != len(set(symbols)):
        raise ValueError("ambiguous generated block stop binding")
    symbols.extend("mb_release_" + owner for owner in sorted({row["owner"] for row, _ in selected
                   if row["owner"] in profile.spec.get("owners", {})}))
    if any(row.get("operation") == "snapshot" for row, _ in selected):
        symbols.extend(["mb_free_bytes", "mb_byte_count"])
    for name in symbols:
        lines.append(f"__typeof__(&{name}) volatile ref_{name} = &{name};")
    lines.append("int main(void) { return 0; }")
    probe.write_bytes(("\n".join(lines) + "\n").encode())
    flags = []
    if WINDOWS:
        flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                 "--sysroot=" + str(profile.compiler.parent / "mingw"), "-rtlib=libgcc",
                 "--ld-path=" + str(profile.cc.parent / "ld.lld.exe")]
    library = work / "bindings.lib" if WINDOWS else pkg / LIB
    run(work, [profile.cc, *flags, "-I", pkg, probe, library, "-o", work / "verify"])
    run(work, [profile.compiler, "create", "cli", "verifyobjc"])
    app = work / "verifyobjc"
    name = profile.spec["module"]
    with (app / "meo.toml").open("a", encoding="utf8") as manifest:
        manifest.write(f'\n[dependencies]\n{name}={{path="../image/{name}"}}\n')
    (app / "src/verifyobjc/main.meo").write_bytes(
        f'module verifyobjc;\nimport {name};\nvoid main() {{}}\n'.encode())
    run(app, [profile.compiler, "build"])


def commit(profile, report, signed, destination):
    """Expose one immutable generation by switching a single reference last."""
    destination.mkdir(parents=True, exist_ok=True)
    pointer = destination / "current.json"
    if pointer.is_symlink() or (pointer.exists() and load(pointer).get("format") != "meo-objc-1"):
        raise ValueError(f"{pointer}: would overwrite an unrelated file")
    with tempfile.TemporaryDirectory(prefix=".stage-", dir=destination) as temp:
        work = Path(temp).resolve()
        image = work / "image"
        generate(profile, report, signed, work, image)
        final = destination / ("release-" + work.name[7:])
        data = encoded(dict(format="meo-objc-1", image=final.name, module=profile.spec["module"],
                            review=sha(encoded(signed)), profile=profile.profile["mode"]))
        pending = work / "next.json"
        pending.write_bytes(data)
        try:
            image.rename(final)
            os.replace(pending, pointer)
        except BaseException:
            # An interrupt immediately after the swap must not delete the winner.
            if not image.exists() and final.is_dir() and (not pointer.exists() or pointer.read_bytes() != data):
                shutil.rmtree(final)
            raise


def execute(args, publish):
    profile = Profile(args.compiler, args.root, args.config)
    report = profile.inspect()
    if args.action == "inspect-objc":
        if args.output.exists():
            raise ValueError("refusing to overwrite an inspection or author input, choose a fresh output")
        decisions = [proposal(r) for r in report["declarations"] if "receiver" in r]
        publish(args.output, encoded(dict(inventory=report, decisions=decisions)))
    else:
        if not MAC and not args.portable_control:
            raise ValueError("generation needs macOS arm64 or an explicit --portable-control")
        if MAC and args.portable_control:
            raise ValueError("use the Apple provider on macOS")
        commit(profile, report, load(args.review), args.output.resolve())
