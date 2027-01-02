"""Offline native-input review for trusted local Meo projects. No build hooks."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from embed_basic import tomllib
from native_types import SCALAR
from archive_input import LIMIT, THIN as THIN_MAGIC, thin_members, walk


def digest_stream(source, prefix=b""):
    h = hashlib.sha256()
    h.update(prefix)
    for block in iter(lambda: source.read(1024 * 1024), b""):
        h.update(block)
    return h.hexdigest()


def digest(file):
    with file.open("rb") as source:
        return digest_stream(source)


def encode(data):
    return (json.dumps(data, sort_keys=True, indent=2) + "\n").encode()


def publish(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=path.parent) as folder:
        temp = Path(folder) / "new"
        temp.write_bytes(data)
        os.replace(temp, path)


def inside(root, name):
    path = (root / name).resolve(strict=True)
    if not path.is_relative_to(root):
        raise ValueError(f"{name}: outside {root}")
    return path


def signature(node):
    if (node["kind"] != "FunctionDecl" or node.get("storageClass") == "static"
            or node.get("inline") or node.get("variadic")):
        return None
    types = []
    for param in node.get("inner", []):
        if param["kind"] == "FullComment":
            continue
        if param["kind"] != "ParmVarDecl":
            return None
        name = param["type"]["qualType"]
        if name not in SCALAR:
            return None
        types.append(name)
    spelling = node["type"]["qualType"]
    result, _, tail = spelling.partition(" (")
    if tail != (", ".join(types) or "void") + ")":
        return None
    if result != "void" and result not in SCALAR:
        return None
    args = ", ".join(f"{SCALAR[t]} argValue{i}" for i, t in enumerate(types))
    return SCALAR.get(result, "void"), args


class Review:
    def __init__(self, compiler, root):
        if os.environ.get("MEO_CLANG"):
            raise ValueError("unset MEO_CLANG for installed toolchain review")
        # Xcode injects search paths into Python subprocesses. The inventory
        # and the delegated build must see the same installed SDK instead.
        for key in ("CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "LIBRARY_PATH"):
            os.environ.pop(key, None)
        self.root = root.resolve(strict=True)
        self.compiler = compiler.resolve(strict=True)
        self.home = self.compiler.parent
        self.cc = self.home / "llvm/bin" / ("clang" + self.compiler.suffix)
        self.flags = ["--no-default-config"] if os.name == "nt" else []
        self.tools = {file.name: digest(file) for file in
                      (self.cc, self.cc.parent / "clang.real", self.cc.parent / "ld.lld",
                       self.cc.parent / "ld.lld.exe") if file.is_file()}
        if os.name == "nt":
            self.flags += ["--target=x86_64-w64-windows-gnu", "--sysroot=" + str(self.home / "mingw")]
        self.target = self.clang("-dumpmachine").strip()
        self.os = {"darwin": "macos", "win32": "windows", "linux": "linux"}[sys.platform]
        self.sdk = None
        if self.os == "macos":
            self.sdk = Path(subprocess.run(
                ["/usr/bin/xcrun", "--sdk", "macosx", "--show-sdk-path"],
                check=True, capture_output=True, text=True).stdout.strip()).resolve(strict=True)
        arch = self.target.split("-")[0]
        self.platform = self.os + "-" + ("arm64" if arch == "aarch64" else arch)
        self.inputs = {}
        self.dependencies = {}
        self.visited = set()
        self.selection = {}
        self.libraries = set()
        self.thin = {}
        self.member_ids = set()

    def clang(self, *args, source=None):
        return subprocess.run([self.cc, *self.flags, *args], check=True, cwd=self.root,
                              input=source, stdout=subprocess.PIPE, text=True, encoding="utf8").stdout

    def installed_header(self, path):
        return any(path.is_relative_to(self.home / folder) for folder in ("llvm", "mingw"))

    def record(self, file):
        file = file.resolve(strict=True)
        if self.installed_header(file):
            key = "@install/" + file.relative_to(self.home).as_posix()
        elif file.is_relative_to(self.root):
            key = file.relative_to(self.root).as_posix()
        elif file.is_relative_to(self.home):
            key = "@install/" + file.relative_to(self.home).as_posix()
        elif self.sdk and file.is_relative_to(self.sdk):
            key = "@sdk/" + file.relative_to(self.sdk).as_posix()
        elif self.os != "windows" and file.is_relative_to(Path("/usr")):
            key = str(file)
        else:
            raise ValueError(f"uncontained include {file}")
        self.dependencies[file] = key
        if key not in self.inputs:
            self.inputs[key] = digest(file)

    def library(self, path):
        if not path.is_file():
            raise ValueError(f"expected a regular native library {path}")
        self.libraries.add(path)
        key = path.relative_to(self.root).as_posix()
        with path.open("rb") as source:
            magic = source.read(8)
            if magic != THIN_MAGIC:
                self.inputs[key] = digest_stream(source, magic)
                return
            before = os.fstat(source.fileno())
            if before.st_nlink != 1:
                raise ValueError(f"{key}: expected thin archive with one link")
            if not len(magic) <= before.st_size <= LIMIT:
                raise ValueError(f"{key}: invalid thin archive size")
            data = magic + source.read(before.st_size - len(magic))
            after = os.fstat(source.fileno())
            if (len(data) != before.st_size or after.st_size != before.st_size or
                    before.st_mtime_ns != after.st_mtime_ns or before.st_ctime_ns != after.st_ctime_ns):
                raise ValueError(f"{key}: thin archive changed during capture")
        try:
            _, hashes, order = walk(path, data, self.member_ids)
        except (OSError, ValueError) as exc:
            raise ValueError(f"{key}: invalid thin archive: {exc}") from exc
        self.inputs[key] = hashlib.sha256(data).hexdigest()
        self.thin[key] = [item.relative_to(self.root).as_posix() for item in order]
        for item, checksum in hashes.items():
            self.inputs[item.relative_to(self.root).as_posix()] = checksum

    def settings(self, package, native):
        flags, seen = [], set()
        dirs = native.get("include_dirs", [])
        if not isinstance(dirs, list) or ("include_dirs" in native and not dirs):
            raise ValueError("native.include_dirs requires an array of directories")
        for name in dirs:
            if not isinstance(name, str) or not name or name.startswith(("/", "\\")) or re.search(r'[:\r\n"]', name):
                raise ValueError("invalid native.include_dirs path")
            path = inside(package, name)
            if not path.is_dir() or path == package or path in seen:
                raise ValueError(f"invalid or duplicate native.include_dirs path: {name}")
            seen.add(path)
            flags.extend(["-I", path])
        defines = native.get("defines", {})
        if not isinstance(defines, dict) or ("defines" in native and not defines):
            raise ValueError("native.defines requires an integer table")
        for name, value in defines.items():
            if (not re.fullmatch(r"[A-Z][A-Z0-9_]*", name) or name.startswith("MEO_") or
                    type(value) is not int or not -(2**31) <= value < 2**31):
                raise ValueError(f"invalid native.defines entry: {name}")
            flags.append(f"-D{name}=({value})")
        if "platform" in native:
            platform = native["platform"]
            mac = platform.get("macos") if isinstance(platform, dict) else None
            names = mac.get("frameworks") if isinstance(mac, dict) else None
            if (not isinstance(names, list) or not names or
                    platform != {"macos": {"frameworks": names}} or
                    any(not isinstance(n, str) or not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*", n)
                        for n in names) or len(set(names)) != len(names)):
                raise ValueError("invalid native.platform.macos.frameworks")
            if self.os == "macos":
                sdk = self.sdk / "System/Library/Frameworks"
                for name in names:
                    self.record(sdk / (name + ".framework") / (name + ".tbd"))
        return flags

    def scan(self, package, path, settings, includes=(), *, header=False):
        flags = [arg for header in includes for arg in ("-include", header)]
        inputs = ["-include", path, "-"] if header else [*flags, path]
        deps = self.clang("-std=c99", "-x", "c", "-M", "-MT", "review",
                          *settings, *inputs, source="" if header else None)
        deps = deps.replace("\\\n", " ").split("review:", 1)[1]
        for word in re.findall(r"(?:\\[ \t#]|[^ \t\n])+", deps):
            name = re.sub(r"\\([ \t#])", r"\1", word).replace("$$", "$")
            file = (self.root / name).resolve(strict=True)
            if (file.is_relative_to(self.root) and not file.is_relative_to(package)
                    and not self.installed_header(file)):
                raise ValueError(f"include outside package: {file}")
            self.record(file)

    def visit(self, package, delivery=False):
        if package in self.visited:
            return
        self.visited.add(package)
        manifest = inside(package, "meo.toml")
        self.record(manifest)
        data = tomllib.loads(manifest.read_text(encoding="utf8"))
        if delivery:
            from native_delivery import check_package, generated
            check_package(self, package, data)
        for dep in data.get("dependencies", {}).values():
            self.visit(inside(self.root, package / dep["path"]), delivery)
        native = data.get("native", {})
        unknown = native.keys() - {"source", "sources", "units", "headers", "libraries", "linked_symbols", "select",
                                   "include_dirs", "defines", "platform"}
        if unknown:
            raise ValueError(f"{manifest}: unsupported inventory settings {sorted(unknown)}")
        settings = self.settings(package, native)
        rules = native.get("select", {})
        if not isinstance(rules, dict):
            raise ValueError(f"{manifest}: native.select must be a table")
        unmatched = set(rules)
        headers = []
        for kind in ("headers", "source", "sources", "units", "libraries"):
            for item in ([native[kind]] if kind == "source" and kind in native else native.get(kind, [])):
                if delivery and package == self.header_package and generated(kind, item):
                    continue
                name = item.replace("{target}", self.platform).replace("{os}", self.os)
                if Path(name).is_absolute():
                    raise ValueError(f"{manifest}: absolute native input {name}")
                if item in rules:
                    symbols = rules[item]
                    if (not isinstance(symbols, list) or not symbols or
                            not all(isinstance(x, str) and x for x in symbols)
                            or len(set(symbols)) != len(symbols)):
                        raise ValueError(f"{manifest}: invalid select rule for {item}")
                    unmatched.discard(item)
                    candidate = (package / name).resolve()
                    if not candidate.is_relative_to(package):
                        raise ValueError(f"{item}: outside {package}")
                    key = candidate.relative_to(self.root).as_posix()
                    self.selection[key] = dict(kind=kind, path=item, symbols=symbols)
                    if not candidate.exists():
                        self.inputs[key] = None
                        continue
                path = inside(package, name)
                if kind == "libraries":
                    self.library(path)
                else:
                    self.record(path)
                    if kind == "headers":
                        if item not in rules:
                            headers.append(path)
                    forced = headers if kind == "units" and not native.get("libraries") else []
                    self.scan(package, path, settings, forced)

        if unmatched:
            raise ValueError(f"{manifest}: unlisted native.select inputs {sorted(unmatched)}")

    def inventory(self, project):
        self.visit(inside(self.root, project))
        result = dict(target=self.target, clang=self.tools, compiler=digest(self.compiler),
                      version=self.clang("--version").splitlines()[0], inputs=self.inputs,
                      selection=self.selection)
        if self.thin:
            result["thin_members"] = self.thin
        return result

    def verify(self, project, pin):
        expected = json.loads(pin.read_bytes())
        actual = self.inventory(project)
        for key in ("target", "version", "clang", "compiler"):
            if actual[key] != expected[key]:
                raise ValueError("inventory drift: " + key)
        for key in sorted(actual["inputs"].keys() | expected["inputs"].keys()):
            if (key not in actual["inputs"] or key not in expected["inputs"] or
                    actual["inputs"][key] != expected["inputs"][key]):
                raise ValueError("inventory drift: " + key)

        if actual["selection"] != expected.get("selection", {}):
            raise ValueError("inventory drift: native.select")
        if self.thin != expected.get("thin_members", {}):
            raise ValueError("inventory drift: thin_members")

    def header(self, name, public_roots=()):
        path = inside(self.root, name)
        package, settings, native = self.root, [], {}
        for parent in path.parents:
            if (parent / "meo.toml").is_file():
                package = parent
                manifest = inside(package, "meo.toml")
                self.record(manifest)
                native = tomllib.loads(manifest.read_text(encoding="utf8")).get("native", {})
                settings = self.settings(package, native)
                break
            if parent == self.root:
                break
        self.header_package = package
        self.header_flags = settings
        self.header_native = native
        for root in public_roots:
            if not root.is_dir() or not root.is_relative_to(package):
                raise ValueError(f"public root must be a package directory: {root}")
        self.dependencies.clear()
        self.scan(package, path, settings, header=True)
        return path, settings

    def pin_provider_units(self):
        native, root = self.header_native, self.header_package
        if native.get("source") != "bindings.h" or "bindings.c" not in native.get("units", []):
            return
        for name in native.get("libraries", []):
            path = inside(root, name)
            if path.suffix != ".a" or Path(name).is_absolute():
                raise ValueError(f"expected a package-local static archive: {name}")
            with path.open("rb") as archive:
                if archive.read(8) != b"!<arch>\n":
                    raise ValueError(f"expected a regular static archive: {name}")
            self.record(path)
        # The generated header and adapter do not exist in the author package.
        for name in native["units"]:
            if name == "bindings.c":
                continue
            path = inside(root, name)
            if path.suffix != ".c" or Path(name).is_absolute():
                raise ValueError(f"invalid provider unit {name}")
            self.scan(root, path, self.header_flags)

    def constants(self, path, settings, names):
        # Use the target frontend only. A generated executable could neither
        # safely inspect an arbitrary header nor run on every review host.
        if len(names) != len(set(names)):
            raise ValueError("duplicate constant name")
        flags = ["-std=c99", "-x", "c", *settings, "-include", path]
        macros = self.clang(*flags, "-E", "-dM", "-", source="")
        definitions = dict(re.findall(r"^#define (\w+)(.*)$", macros, re.MULTILINE))
        probes = []
        for index, symbol in enumerate(names):
            if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*", symbol):
                raise ValueError(f"invalid constant name: {symbol}")
            if definitions.get(symbol, "").startswith("("):
                raise ValueError(f"{symbol}: function-like macro requires an adapter")
            # Each result fits C int, even for UINT64_MAX. The cast after
            # integer promotion sign-extends negative narrow constants.
            expressions = [f"sizeof({symbol}) * __CHAR_BIT__",
                           f"((__typeof__({symbol}))-1 < (__typeof__({symbol}))0)"]
            expressions += [f"(((unsigned long long)(({symbol}) | 0) >> {n}) & 65535)"
                            for n in (0, 16, 32, 48)]
            probes.extend(f"__meo_{index}_{i} = (int)({expr})" for i, expr in enumerate(expressions))
        source = "enum __MeoIntegerValues {\n" + ",\n".join(probes) + "\n};\n"
        ast = json.loads(self.clang(*flags, "-Werror=gnu-folding-constant", "-Werror=integer-overflow",
                                    "-Werror=shift-count-overflow", "-fsyntax-only",
                                    "-Xclang", "-ast-dump=json", "-", source=source))
        enums, values = set(), {}
        for node in ast["inner"]:
            if node["kind"] != "EnumDecl":
                continue
            for entry in node.get("inner", []):
                if entry["kind"] != "EnumConstantDecl":
                    continue
                if node.get("name") == "__MeoIntegerValues":
                    values[entry["name"]] = int(entry["inner"][0]["value"])
                else:
                    enums.add(entry["name"])
        result = {}
        for index, symbol in enumerate(names):
            if (symbol in definitions) == (symbol in enums):
                raise ValueError(f"{symbol}: expected an unambiguous enumerator or integer macro")
            width, sign, *parts = (values[f"__meo_{index}_{n}"] for n in range(6))
            if width not in (8, 16, 32, 64):
                raise ValueError(f"{symbol}: unsupported integer width {width}")
            value = sum(part << (16 * i) for i, part in enumerate(parts))
            if sign and value >= 1 << 63:
                value -= 1 << 64
            result[symbol] = dict(kind="enumerator" if symbol in enums else "macro",
                                  width=width, signed=bool(sign), value=value)
        return result

    def verify_constants(self, name, report):
        expected = report.get("constants")
        if not isinstance(expected, dict) or not expected:
            raise ValueError("missing reviewed constants")
        if name != report.get("constant_header") or self.target != report.get("target"):
            raise ValueError("constant header or target changed")
        path, settings = self.header(name)
        actual = self.constants(path, settings, list(expected))
        checks = []
        for symbol, fields in actual.items():
            if not isinstance(expected[symbol], dict):
                raise ValueError(f"invalid reviewed constant: {symbol}")
            for field, value in fields.items():
                old = expected[symbol].get(field)
                if type(value) != type(old) or value != old:
                    raise ValueError(f"{name}: {symbol} {field} changed from {old} to {value}")
            # Emit only validated names and integers, never report text.
            bits = fields["value"] % (1 << 64)
            checks.extend([
                f'_Static_assert(sizeof({symbol}) * __CHAR_BIT__ == {fields["width"]}, "{symbol} width");',
                f'_Static_assert(((__typeof__({symbol}))-1 < (__typeof__({symbol}))0) == '
                f'{int(fields["signed"])}, "{symbol} signedness");',
                f'_Static_assert((unsigned long long)(({symbol}) | 0) == {bits}ULL, "{symbol} value");'])
        if "provider" in report:
            self.pin_provider_units()
        if self.inputs != report.get("inputs") or self.tools != report.get("clang"):
            raise ValueError("constant inputs or toolchain changed")
        source = "\n".join(checks) + "\n"
        self.clang("-std=c99", "-x", "c", *settings, "-include", path, "-fsyntax-only", "-", source=source)
        return source.encode()

    def generate(self, name, constants=(), public_roots=(), symbols=(), version_file=None, delivery=None):
        from native_discovery import discover
        if any(Path(root).is_absolute() for root in public_roots):
            raise ValueError("expected a workspace-relative public root")
        roots = [inside(self.root, root) for root in public_roots]
        if len(roots) != len(set(roots)):
            raise ValueError("duplicate public root")
        path, settings = self.header(name, roots)
        measured = self.constants(path, settings, constants) if constants else {}
        report = discover(self, path, settings, roots, symbols, measured, signature)
        report.update(target=self.target, clang=self.tools, inputs=self.inputs)
        if measured:
            report.update(constant_header=name, constants=measured)
        if delivery is not None:
            from native_delivery import inspect
            if not version_file:
                raise ValueError("--delivery requires --provider-version-file")
            report["delivery"] = inspect(self, delivery, version_file, digest)
        if version_file is not None:
            from native_author import pin
            pin(self, report, version_file, digest)
        return report


def stage(destination, files):
    destination.mkdir(parents=True, exist_ok=True)
    names = set()
    with tempfile.TemporaryDirectory(dir=destination) as folder:
        package = Path(folder) / "image"
        package.mkdir()
        for file in files:
            if file.name.casefold() in names:
                raise ValueError(f"staging collision: {file.name}")
            names.add(file.name.casefold())
            shutil.copy2(file, package / file.name)
            if digest(file) != digest(package / file.name):
                raise ValueError(f"staging mismatch: {file}")
        # The old pointer remains valid throughout copying and publication.
        image = destination / ("release-" + Path(folder).name)
        package.rename(image)
        try:
            publish(destination / "current.json", encode({"image": image.name, "program": files[0].name}))
        except BaseException:
            shutil.rmtree(image)
            raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--root", type=Path, required=True)
    sub = parser.add_subparsers(dest="action", required=True)
    for action in ("pin", "verify", "build", "stage"):
        cmd = sub.add_parser(action)
        cmd.add_argument("project")
        cmd.add_argument("pin", type=Path)
        if action == "stage":
            cmd.add_argument("destination", type=Path)
            cmd.add_argument("--ship", action="append", default=[])
    cmd = sub.add_parser("verify-release", help="check an extracted release against a trusted receipt digest")
    cmd.add_argument("image", type=Path)
    cmd.add_argument("--digest", required=True)
    cmd = sub.add_parser("generate-support", help="emit a private C registry and retained byte store")
    cmd.add_argument("output", type=Path)
    cmd.add_argument("--prefix", required=True)
    cmd.add_argument("--slots", type=int, required=True)
    cmd = sub.add_parser("draft", help="create incomplete decisions from a verified inspection")
    cmd.add_argument("report", type=Path)
    cmd.add_argument("output", type=Path)
    cmd = sub.add_parser("review", help="validate and expand explicit per-function author decisions")
    cmd.add_argument("report", type=Path)
    cmd.add_argument("output", type=Path)
    cmd.add_argument("--decisions", type=Path, required=True)
    cmd = sub.add_parser("review-diff", help="compare two inspections or expanded reviews")
    cmd.add_argument("before", type=Path)
    cmd.add_argument("after", type=Path)
    for action in ("inspect", "generate", "generate-package", "verify-constants"):
        cmd = sub.add_parser(action)
        cmd.add_argument("header")
        cmd.add_argument("report" if action == "verify-constants" else "output", type=Path)
        if action == "inspect":
            cmd.add_argument("--constants", nargs="+", default=[])
            cmd.add_argument("--delivery", help="workspace-relative local project and shipment JSON")
            cmd.add_argument("--provider-version-file", help="workspace-relative provider version stamp")
            cmd.add_argument("--public-root", action="append", default=[],
                             help="also export reached headers below this workspace-relative directory")
            cmd.add_argument("--symbols", nargs="+", default=[],
                             help="explain each requested symbol and limit scalar candidates")
        if action == "verify-constants":
            cmd.add_argument("--finals", type=Path, help="create public final declarations for verified integer constants")
            cmd.add_argument("--assertions", type=Path,
                             help="publish C checks to include after the reviewed header")
        if action in ("generate", "generate-package"):
            cmd.add_argument("--review", type=Path, required=True)
    for action in ("inspect-objc", "generate-objc"):
        cmd = sub.add_parser(action)
        cmd.add_argument("config", help="author JSON with ordered package-local inputs")
        cmd.add_argument("output", type=Path)
        if action == "generate-objc":
            cmd.add_argument("--review", type=Path, required=True)
            cmd.add_argument("--portable-control", action="store_true",
                             help="compile a supplied portable C control on Windows or Linux")
    args = parser.parse_args()
    if args.action == "generate-support":
        from native_resources import support_header
        data = support_header(args.prefix, args.slots)
        target = args.output.resolve()
        if (not target.is_relative_to(args.root.resolve()) or target.suffix != ".h" or
                args.output.is_symlink() or (target.exists() and not target.read_bytes().startswith(
                    b"/* Generated Meo resource support. */\n"))):
            raise ValueError("expected a new or generated package-local support header")
        publish(target, data)
        return
    if args.action in ("inspect-objc", "generate-objc"):
        from objc.bindings import execute
        return execute(args, publish)
    from native_author import changes, generate, read_document, review_document
    if args.action == "review-diff":
        print(encode(changes(read_document(args.before), read_document(args.after))).decode(), end="")
        return
    review = Review(args.compiler, args.root)
    if args.action == "verify-release":
        from native_delivery import verify
        verify(review, args.image, args.digest, digest)
    elif args.action == "inspect":
        publish(args.output, encode(review.generate(args.header, args.constants, args.public_root,
                                                    args.symbols, args.provider_version_file, args.delivery)))
    elif args.action == "draft":
        from native_author import replay
        from native_contracts import draft_decisions
        data = encode(draft_decisions(replay(review, read_document(args.report))))
        with tempfile.TemporaryDirectory(dir=args.output.parent) as folder:
            staged = Path(folder) / "draft.json"
            staged.write_bytes(data)
            os.link(staged, args.output)
    elif args.action == "review":
        result = review_document(review, read_document(args.report), read_document(args.decisions))
        publish(args.output, encode(result))
        print(encode(result["contracts"]).decode(), end="")
    elif args.action == "verify-constants":
        report = read_document(args.report)
        checks = review.verify_constants(args.header, report)
        if args.finals:
            from native_contracts import final_declarations
            if args.assertions:
                raise ValueError("choose assertions or finals")
            with tempfile.TemporaryDirectory(dir=args.finals.parent) as folder:
                staged = Path(folder) / "finals.meo"
                staged.write_bytes(final_declarations(report["constants"]).encode())
                os.link(staged, args.finals)
        if args.assertions:
            publish(args.assertions, checks)
    elif args.action == "generate-package":
        from native_package import commit
        commit(review, args.header, read_document(args.review), args.output, encode)
    elif args.action == "generate":
        publish(args.output, generate(review, args.header, read_document(args.review)))
    elif args.action == "pin":
        publish(args.pin, encode(review.inventory(args.project)))
    else:
        review.verify(args.project, args.pin)
        if args.action in ("build", "stage"):
            app = inside(review.root, args.project)
            subprocess.run([review.compiler, "build", "--locked"], cwd=app, check=True)
            if args.action == "stage":
                # Do not ship a provider edited while the build was running.
                Review(args.compiler, args.root).verify(args.project, args.pin)
                name = tomllib.loads((app / "meo.toml").read_text(encoding="utf8"))["package"]["name"]
                files = [inside(app, "build/" + name + review.compiler.suffix)]
                for item in args.ship:
                    lib = inside(review.root, item)
                    if lib not in review.libraries:
                        raise ValueError("undeclared shipment: " + item)
                    files.append(lib)
                missing = sorted(lib.name for lib in review.libraries - set(files)
                                 if lib.suffix.lower() in (".dll", ".dylib", ".so") or ".so." in lib.name)
                if missing:
                    raise ValueError("staging requires explicit --ship for " + ", ".join(missing))
                stage(args.destination, files)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        sys.exit(f"native review: {error}")
