"""Author-only capture and delivery of a target-specific, locked local workspace."""
import hashlib
from pathlib import Path
import re
import shutil
import stat
import unicodedata
import zipfile

from archive_input import ARCHIVE, LIMIT, THIN, walk
from embed_basic import tomllib
from native_author import read_document
from native_contracts import fields, require
from native_providers import inventory

FORMAT = "meo-native-release-1"


def portable(name):
    require(isinstance(name, str) and name and not re.search(r'[\\:*?"<>|\x00-\x1f\x7f]', name),
            f"invalid release path {name!r}")
    for part in name.split("/"):
        require(part and not part.endswith((" ", ".")) and
                not re.fullmatch(r"(con|prn|aux|nul|com[1-9]|lpt[1-9])(\..*)?", part, re.I),
                f"invalid release path {name!r}")
    return unicodedata.normalize("NFC", name).casefold()


def local(root, name, directory=False):
    portable(name)
    path = root
    for part in name.split("/"):
        path = path / part
        info = path.lstat()
        require(not stat.S_ISLNK(info.st_mode) and not getattr(info, "st_file_attributes", 0) &
                stat.FILE_ATTRIBUTE_REPARSE_POINT, f"{name}: release links are unsupported")
    require(path.is_dir() if directory else path.is_file(), f"{name}: invalid release input")
    return path


def check_package(tool, package, data):
    """Constrain existing path dependencies. Only the driver can resolve the lock."""
    key = package.relative_to(tool.root).as_posix()
    require("/" not in key and key == data.get("package", {}).get("name"),
            f"{key}: expected sibling package with matching name")
    local(tool.root, key + "/meo.toml")
    for name, dep in data.get("dependencies", {}).items():
        require(isinstance(dep, dict) and dep.get("path") == "../" + name and "/" not in name,
                f"{key}: expected a sibling local dependency {name}")
        local(tool.root, name, True)
    native = data.get("native", {})
    require(not native.get("select"), f"{key}: conditional delivery needs an explicit active set")
    for name in native.get("include_dirs", []):
        local(package, name, True)
    for kind in ("headers", "source", "sources", "units", "libraries"):
        for name in ([native[kind]] if kind == "source" and kind in native else native.get(kind, [])):
            if package == tool.header_package and generated(kind, name):
                continue
            local(package, name.replace("{target}", tool.platform).replace("{os}", tool.os))
    source = local(package, "src", True)
    for path in source.rglob("*.meo"):
        tool.record(local(package, path.relative_to(package).as_posix()))


def generated(kind, name):
    return ((kind in ("headers", "source") and name == "bindings.h") or
            (kind == "units" and name == "bindings.c"))


def inspect(tool, config, version, digest):
    recipe = local(tool.root, config)
    options = read_document(recipe)
    fields(options, ("project", "assets", "notices"))
    project = options["project"]
    require(isinstance(project, str) and "/" not in project, "expected an application directory")
    app = local(tool.root, project, True)
    local(app, "meo.toml")
    tool.visit(app, delivery=True)
    require(tool.header_package in tool.visited, "binding package not in the application graph")
    tool.record(local(app, "meo.lock"))
    tool.record(local(tool.root, version))
    configs = {}
    for folder in sorted(tool.visited):
        cfg = tomllib.loads((folder / "meo.toml").read_text(encoding="utf8"))
        if folder == app:
            require(cfg["package"].get("kind") == "application", "expected a CLI delivery project")
        configs[folder.name] = dict(dependencies=list(cfg.get("dependencies", {})), native=cfg.get("native", {}))
    inputs = {name for name in tool.inputs if not name.startswith("@install/") and not Path(name).is_absolute()}
    for name in inputs:
        require(name.split("/")[0] in configs, f"{name}: outside delivered packages")
        local(tool.root, name)
    names = {portable(key) for key in inputs}
    require(len(names) == len(inputs), "release input collision")
    for field in ("assets", "notices"):
        require(isinstance(options[field], list), f"expected {field} array")
        for name in options[field]:
            key = portable(name)
            require(key not in names and "/" in name and name.split("/")[0] in configs and
                    name.split("/")[1].casefold() not in ("src", "build", "meo.toml", "meo.lock"),
                    f"{name}: release path collision or unrelated file")
            names.add(key)
            tool.record(local(tool.root, name))
            inputs.add(name)
    for path in sorted(tool.libraries):
        if path.suffix != ".a":
            continue
        require(path.stat().st_size <= LIMIT, f"{path.name}: archive exceeds capture limit")
        data = path.read_bytes()
        require(data[:8] in (ARCHIVE, THIN), f"{path.name}: expected indexed native archive, no bitcode or LTO")
        leaves, _, _ = walk(path, data)
        for label, obj, _ in leaves:
            require(not obj.startswith((b"BC\xc0\xde", b"\xde\xc0\x17\x0b")),
                    f"{path.name}: {label}: prepare bitcode offline, direct LTO is unsupported")
    providers, readers = inventory(tool, digest)
    return dict(config=config, configuration=digest(recipe), project=project, packages=configs,
                assets=options["assets"], notices=options["notices"], platform=tool.platform,
                providers=providers, readers=readers, members=tool.thin, files=sorted(inputs))


def capture(tool, report, image, digest):
    plan = report["delivery"]
    originals = {tool.root / plan["config"]: plan["configuration"]}
    for name in plan["files"]:
        src = local(tool.root, name)
        dst = image / name
        dst.parent.mkdir(parents=True, exist_ok=True)
        require(not dst.exists(), f"{name}: colliding release file")
        shutil.copyfile(src, dst)
        originals[src] = report["inputs"][name]
        require(digest(dst) == originals[src], f"{name}: changed while staging")
    for name, package in plan["packages"].items():
        for directory in package["native"].get("include_dirs", []):
            (image / name / directory).mkdir(parents=True, exist_ok=True)
    # Keep the complete pinned archive graph intact. The ordinary driver checks
    # indexes and targets and flattens the selected members in private storage.
    for name in plan["providers"]:
        for folder in ("build", "build/debug"):
            dst = image / plan["project"] / folder / Path(name).name
            dst.parent.mkdir(parents=True, exist_ok=True)
            require(not dst.exists(), f"{name}: runtime path collision")
            shutil.copyfile(image / name, dst)
            require(digest(dst) == report["inputs"][name], f"{name}: runtime copy changed")
    return originals


def contents(root, digest, forbidden=()):
    files, seen, empty = {}, set(), []
    for path in sorted(root.rglob("*")):
        name = path.relative_to(root).as_posix()
        key = portable(name)
        require(key not in seen, f"{name}: release path collision")
        seen.add(key)
        local(root, name, path.is_dir())
        if path.is_dir():
            if not any(path.iterdir()):
                empty.append(name)
        elif name != "receipt.json":
            if forbidden:
                with path.open("rb") as source:
                    tail = b""
                    for chunk in iter(lambda: source.read(1024 * 1024), b""):
                        block = tail + chunk
                        require(all(prefix not in block for prefix in forbidden), f"{name}: embedded author path")
                        tail = block[-max(map(len, forbidden)):]
            files[name] = digest(path)
    return files, empty


def verify(tool, image, expected, digest):
    receipt = local(image, "receipt.json")
    require(re.fullmatch("[0-9a-f]{64}", expected) and digest(receipt) == expected,
            "release receipt does not match the trusted SHA-256")
    data = read_document(receipt)
    require(data["format"] == FORMAT and data["target"] == tool.target and
            data["configuration"]["platform"] == tool.platform, "incompatible release target")
    files, empty = contents(image, digest)
    for name in sorted(files.keys() | data["files"].keys()):
        require(files.get(name) == data["files"].get(name), f"{name}: release file missing, added or changed")
    require(empty == data["empty"], "release directory changed")
    return data


def seal(tool, image, approved, encode, digest):
    report = approved["report"]
    forbidden = {text.encode(codec) for root in (tool.root, tool.home, image.parent)
                 for text in (str(root), root.as_posix()) for codec in ("utf8", "utf-16-le")}
    files, empty = contents(image, digest, forbidden)
    receipt = dict(format=FORMAT, target=report["target"], configuration=report["delivery"],
                   tools=report["tools"], clang=report["clang"], provider=report["provider"],
                   review=approved["review_id"], files=files, empty=empty)
    data = encode(receipt)
    require(all(prefix not in data for prefix in forbidden), "embedded author path in receipt")
    (image / "receipt.json").write_bytes(data)
    expected = hashlib.sha256(data).hexdigest()
    verify(tool, image, expected, digest)
    archive = image.parent / "bundle.zip"
    with zipfile.ZipFile(archive, "x") as bundle:
        for name in [*(d + "/" for d in empty), *sorted([*files, "receipt.json"])]:
            item = zipfile.ZipInfo(name)
            item.create_system = 3
            if name.endswith("/"):
                item.external_attr = (0o40755 << 16) | 16
                bundle.writestr(item, b"")
            else:
                item.external_attr = 0o100644 << 16
                item.compress_type = zipfile.ZIP_DEFLATED
                with (image / name).open("rb") as source, bundle.open(item, "w") as out:
                    shutil.copyfileobj(source, out)
    with zipfile.ZipFile(archive) as bundle:
        for name, checksum in {**files, "receipt.json": expected}.items():
            with bundle.open(name) as source:
                h = hashlib.sha256()
                for block in iter(lambda: source.read(1024 * 1024), b""):
                    h.update(block)
            require(h.hexdigest() == checksum, f"{name}: archive copy changed")
    return expected, digest(archive)
