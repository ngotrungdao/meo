"""Inventory the selected headers with target Clang. No SDK or object pointers in reports."""
import hashlib
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import tempfile

from . import blocks, delegates, ownership

SUPPORT = Path(__file__).resolve().parent
MAC = sys.platform == "darwin"
WINDOWS = os.name == "nt"
TARGET = "arm64-apple-macos11.0"
IDENT = re.compile(r"[A-Za-z][A-Za-z0-9_]*")
# Canonical Clang spellings. Preserve rank, receiver position and argument order.
SHAPES = {
    ("int",): "MD_INT",
    ("long",): "MD_LONG",
    ("void", "long"): "MD_VOID_LONG",
    ("long long", "int", "long long"): "MD_LLONG_INT_LLONG",
    ("_Bool", "long"): "MD_BOOL_LONG",
    ("double", "float", "double"): "MD_DOUBLE_FLOAT_DOUBLE",
}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def encoded(data):
    return (json.dumps(data, sort_keys=True, indent=2) + "\n").encode()


def load(path):
    def unique(pairs):
        result = {}
        for key, value in pairs:
            if key in result:
                raise ValueError(f"{path}: duplicate key {key}")
            result[key] = value
        return result
    data = json.loads(path.read_bytes(), object_pairs_hook=unique)
    if not isinstance(data, dict):
        raise ValueError(f"{path}: expected JSON object")
    return data


def local(root, name, directory=False):
    if (not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9_][A-Za-z0-9_ ./-]*", name)
            or ".." in name.split("/") or Path(name).as_posix() != name):
        raise ValueError(f"invalid package path {name!r}")
    path = root / name
    if path.resolve(strict=True) != path or not (path.is_dir() if directory else path.is_file()):
        raise ValueError(f"{name}: expected a package-local input without symlinks")
    return path


def run(root, cmd, source=b""):
    env = dict(os.environ)
    for key in ("CPATH", "C_INCLUDE_PATH", "OBJC_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "LIBRARY_PATH",
                "SDKROOT", "MACOSX_DEPLOYMENT_TARGET", "MEO_CLANG", "CCC_OVERRIDE_OPTIONS"):
        env.pop(key, None)
    if Path(cmd[0]).name == "clang.real":
        env["LD_LIBRARY_PATH"] = str(Path(cmd[0]).parents[1] / "lib")
    with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err, subprocess.Popen(
            cmd, cwd=root, env=env, stdin=subprocess.PIPE, stdout=out, stderr=err,
            start_new_session=not WINDOWS) as child:
        try:
            child.communicate(source, timeout=90)
        except BaseException:
            if not WINDOWS:
                try:
                    os.killpg(child.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
            else:
                child.kill()
            child.wait()
            raise
        err.seek(0)
        diagnostics = err.read().decode("utf8", "replace")
        if child.returncode:
            message = "\n".join(s for s in diagnostics.splitlines() if not re.match(r"^\.+ ", s))
            raise ValueError(f"{cmd[0]} exited {child.returncode}\n{message}")
        if out.tell() > 64 * 1024 * 1024:
            raise ValueError("Clang inventory exceeds 64 MiB, select a smaller header set")
        out.seek(0)
        return out.read(), diagnostics


def tool(root, *argv):
    return run(root, argv)[0].decode().strip()


class Profile:
    def __init__(self, compiler, root, config):
        self.root = root.resolve(strict=True)
        self.config = config
        self.compiler = compiler.resolve(strict=True)
        self.spec = spec = load(local(self.root, config))
        ownership.configure(spec.get("owners", {}), IDENT)
        keys = {"blocks", "frameworks", "owners", "headers", "include_dirs", "defines", "module", "wrapper", "support", "implementation", "control"}
        if set(spec) - keys or not isinstance(spec.get("module"), str) or not IDENT.fullmatch(spec["module"]):
            raise ValueError(f"{config}: invalid module or unknown Objective-C settings")
        frameworks = spec.get("frameworks", [])
        if (not isinstance(frameworks, list) or any(f not in ("AppKit", "Metal") for f in frameworks)
                or len(frameworks) != len(set(frameworks))):
            raise ValueError(f"{config}: unsupported author framework")
        if spec["module"].casefold() == "author":
            raise ValueError(f"{config}: module collides with the author directory")
        self.files = {}
        for key in ("headers", "include_dirs"):
            names = spec.setdefault(key, [])
            if not isinstance(names, list) or not all(isinstance(n, str) for n in names) or len(set(names)) != len(names):
                raise ValueError(f"{config}: expected unique ordered {key}")
            for name in names:
                local(self.root, name, key == "include_dirs")
        if not spec["headers"]:
            raise ValueError(f"{config}: no headers selected")
        for key in ("wrapper", "support", "implementation", "control"):
            if key in spec:
                self.record(local(self.root, spec[key]))
        macros = spec.setdefault("defines", {})
        if not isinstance(macros, dict) or any(not IDENT.fullmatch(k) or type(v) is not int
                or not -(2**31) <= v < 2**31 for k, v in macros.items()):
            raise ValueError(f"{config}: expected named integer definitions")
        self.options = ["-DMB_BUILD", "-O2", "-ffp-contract=off", "-I", str(self.root)] + [
            "-I" + n for n in spec["include_dirs"]] + [
            f"-D{k}={v}" for k, v in sorted(macros.items())]
        self.cc = Path("/usr/bin/clang") if MAC else self.compiler.parent / "llvm/bin" / (
            "clang" + self.compiler.suffix)
        # The Linux C launcher injects Linux system includes and a GCC toolchain.
        # Use its packaged frontend without those host headers for cross-parsing.
        self.frontend = self.cc.with_name("clang.real") if sys.platform == "linux" else self.cc
        self.flags = ["--no-default-config", "-target", TARGET, "-std=c17", "-fno-modules",
                      "-fno-objc-arc", "-fobjc-exceptions", "-fblocks", "-Werror"]
        if any("delegate" in owner for owner in spec.get("owners", {}).values()):
            self.flags.append("-fobjc-weak")
        self.system = {}
        sdk = None
        if MAC:
            def sdk_info(option):
                return tool(self.root, "/usr/bin/xcrun", "--sdk", "macosx", option)
            path = Path(sdk_info("--show-sdk-path"))
            self.system["@sdk"] = path.resolve(strict=True)
            self.system["@clang"] = Path(tool(self.root, self.cc, "-print-resource-dir")).resolve(strict=True)
            sdk = dict(version=sdk_info("--show-sdk-version"), build=sdk_info("--show-sdk-build-version"))
            self.flags += ["-isysroot", str(path)]
        else:
            # Cross-parse a freestanding header. Never import or link an Apple runtime here.
            self.flags.append("-nostdinc")
        self.profile = dict(target=TARGET, deployment="11.0", sdk=sdk,
                            mode="apple" if MAC else "control-" + sys.platform,
                            clang=tool(self.root, self.frontend, "--version").splitlines()[0],
                            compiler=sha(self.compiler.read_bytes()),
                            support={f: sha((SUPPORT / f).read_bytes()) for f in
                                     ("dispatch.h", "dispatch.m", "inventory.py", "bindings.py", "ownership.py", "owners.h", "snapshot.inc", "delegates.py", "delegates.h", "blocks.py", "blocks.h")})

    def record(self, path):
        path = path.resolve(strict=True)
        if path.is_relative_to(self.root):
            key = path.relative_to(self.root).as_posix()
        else:
            key = next((tag + "/" + path.relative_to(directory).as_posix()
                        for tag, directory in self.system.items() if path.is_relative_to(directory)), None)
            if not key:
                raise ValueError(f"uncontained Objective-C include {path}")
        value = sha(path.read_bytes())
        if self.files.setdefault(key, value) != value:
            raise ValueError(f"{key}: changed during inspection")

    def inspect(self):
        headers = {name: local(self.root, name).read_bytes() for name in self.spec["headers"]}
        unit = "".join(f'#import "{h}"\n' for h in headers)
        for h in headers:
            self.record(self.root / h)
        data, diagnostics = run(self.root, [self.frontend, *self.flags, *self.options, "-x", "objective-c",
                                "-fsyntax-only", "-H", "-Xclang", "-ast-dump=json", "-"], unit.encode())
        for path in re.findall(r"^\.+ (.+)$", diagnostics, re.M):
            self.record(self.root / path.strip())
        rows = collect(json.loads(data)["inner"], headers, self.root, self.spec.get("owners", {}))
        blocks.inspect(rows, self.spec.get("blocks", {}))
        return dict(schema=1, settings=self.spec, profile=self.profile, inputs=self.files, declarations=rows)


def location(node, path, data):
    loc = node.get("range", {})
    start = loc.get("begin", node.get("loc", {}))
    end = loc.get("end", start)
    start, end = start.get("expansionLoc", start), end.get("expansionLoc", end)
    a = start.get("offset", 0)
    b = end.get("offset", a) + end.get("tokLen", 0)

    def point(index):
        return [1 + data.count(b"\n", 0, index), index - data.rfind(b"\n", 0, index)]
    return dict(file=path, start=point(a), end=point(b)), data[a:b].decode("utf8", "replace")


def attributes(node, path, data):
    result = []
    for item in node.get("inner", []):
        if item["kind"].endswith("Attr"):
            span, text = location(item, path, data)
            result.append(dict(kind=item["kind"], spelling=text, span=span))
    return result


def typed(info):
    # Apple Clang spells the arm64 BOOL underlying type as bool in its JSON.
    # Keep the source spelling. The dispatch library also asserts _Bool at compile time.
    canonical = info.get("desugaredQualType", info["qualType"])
    return dict(spelling=info["qualType"], canonical="_Bool" if canonical == "bool" else canonical)


def collect(nodes, headers, root, owners=None):
    owners = owners or {}
    rows, current = [], None
    for node in nodes:
        loc = node.get("loc", {})
        file = loc.get("expansionLoc", loc).get("file")
        if file:
            candidate = (root / file).resolve()
            current = candidate.relative_to(root).as_posix() if candidate.is_relative_to(root) else None
        if current not in headers or node.get("isImplicit"):
            continue
        data = headers[current]
        kind, name = node["kind"], node.get("name", "")
        span, text = location(node, current, data)
        attrs = attributes(node, current, data)
        owner = node.get("interface", {}).get("name", name)
        container = kind in ("ObjCInterfaceDecl", "ObjCProtocolDecl", "ObjCCategoryDecl")
        row = dict(kind=kind, name=name, span=span, attributes=attrs)
        if kind == "ObjCProtocolDecl":
            row["protocol_source"] = text
        if container:
            row.update(owner=owner, superclass=node.get("super", {}).get("name"),
                       protocols=[p["name"] for p in node.get("protocols", [])],
                       forward="@end" not in text)
        else:
            row["declaration"] = text
        rows.append(row)
        if not container:
            continue
        sealed = (kind == "ObjCInterfaceDecl" and any(
            a["kind"] == "ObjCSubclassingRestrictedAttr" for a in attrs))
        for item in node.get("inner", []):
            subkind = item["kind"]
            if subkind.endswith("Attr"):
                continue
            where, decl = location(item, current, data)
            child = dict(kind=subkind, owner=owner, context=name, name=item.get("name", ""),
                         span=where, declaration=decl, attributes=attributes(item, current, data))
            rows.append(child)
            if subkind == "ObjCPropertyDecl":
                child.update(type=typed(item["type"]),
                             modifiers=sorted(k for k, v in item.items() if v is True))
            if subkind != "ObjCMethodDecl":
                continue
            selector = item["name"]
            params = [dict(name=p.get("name", ""), type=typed(p["type"]),
                           span=location(p, current, data)[0], attributes=attributes(p, current, data))
                      for p in item.get("inner", []) if p["kind"] == "ParmVarDecl"]
            result = typed(item["returnType"])
            receiver = "instance" if item["instance"] else "class"
            signature = (result["canonical"], *(p["type"]["canonical"] for p in params))
            child.update(container=kind, receiver=receiver, result=result, parameters=params,
                         variadic=bool(item.get("variadic")), implicit=bool(item.get("isImplicit")))
            blockers = []
            if not sealed:
                blockers.append("requires a sealed interface")
            if item.get("variadic"):
                blockers.append("variadic")
            if (child["attributes"] or any(p["attributes"] for p in params)
                    or any(a["kind"] != "ObjCSubclassingRestrictedAttr" for a in attrs)):
                blockers.append("declaration attributes need review")
            if signature not in SHAPES:
                blockers.append("unsupported ABI or ownership")
            if (not IDENT.fullmatch(owner) or not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_:]*", selector)
                    or selector.count(":") != len(params)):
                blockers.append("unsupported name or arity")
            child.update(shape=SHAPES.get(signature), blockers=blockers,
                         suggested=f'mb_{owner}_{receiver[0]}_{selector.replace(":", "_")}')
            ownership.classify(child, owners.get(owner), row)
    if not rows:
        raise ValueError("no declarations in the selected Objective-C headers")
    groups = {}
    for index, r in enumerate(rows):
        r["id"] = index
        if "receiver" in r:
            groups.setdefault((r["owner"], r["receiver"], r["name"]), []).append(r)
    for matches in groups.values():
        if len(matches) > 1:
            for row in matches:
                row["blockers"].append("conflicting declarations, select an unambiguous header set")
    ownership.check_pairs(rows, owners)
    delegates.extend(rows, owners)
    return rows
