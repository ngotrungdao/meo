"""Audit shipped readiness declarations and exercise a V1 embedded SDK."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import re
import shutil
import subprocess
import sys
import tempfile
from unittest.mock import patch

ROOT = TESTS.parent
FIXTURES = ROOT / "tests"
import embed_basic


def check_native(native):
    # New metadata must be reviewed before it can define a shipped API.
    extra = set(native) - {"source", "sources", "select", "units", "headers",
                           "libraries", "linked_symbols"}
    if extra:
        raise ValueError(f"unexpected native metadata: {sorted(extra)}")


def check_core(text, names):
    for token in re.findall(r"[A-Za-z_][A-Za-z_0-9]*", text):
        if token in names or token.startswith(("meo_tcp_", "MEO_TCP_", "meoNet", "MeoTcp")):
            raise ValueError("provider-specific token " + token)


def check_contract(source, legacy):
    blocks = re.findall(r'extern\s+"C"\s+readiness\s*\{([^{}]*)\}', source)
    if len(blocks) != 1 or blocks[0].split() != legacy.split():
        raise ValueError("shipped readiness declarations differ from the frozen V1 API")


def reject(check, *args):
    try:
        check(*args)
    except ValueError:
        return
    raise AssertionError(f"negative control escaped {check.__name__}")


def legacy_probe(cc):
    # Only the temporary compiler_modules.c includes the legacy snapshot.
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        lib = shutil.copytree(ROOT / "stdlib", root / "stdlib")
        (lib / "net/src/net/ready.meo").unlink()
        with (lib / "net/meo.toml").open("a", encoding="utf-8") as manifest:
            manifest.write("\n" + (FIXTURES / "stdlib/network/net_legacy.toml").read_text())
        with patch.object(embed_basic, "ROOT", root):
            (root / "embedded_basic.h").write_bytes(embed_basic.render().encode())
        shutil.copy2(ROOT / "compiler/src/core/compiler_modules.c", root)
        from tests.compiler.analysis import run_compiler_probe as probe
        original = probe.sources

        def units(group):
            return [root / path.name if path.name == "compiler_modules.c" else path
                    for path in original(group)]

        args = ["probe", "--cc", str(cc), "--run-generated", "--winsock",
                "--positive", str(FIXTURES / "language/modules/projects/net_identity/main.meo")]
        with patch.object(probe, "sources", units), patch.object(sys, "argv", args):
            probe.main()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", type=Path, help="Also compile and run a legacy embedded SDK")
    args = parser.parse_args()
    legacy = embed_basic.tomllib.loads((FIXTURES / "stdlib/network/net_legacy.toml").read_text())["readiness"]
    source = (ROOT / "stdlib/net/src/net/ready.meo").read_text()
    check_contract(source, legacy)
    names = {word for line in legacy.split(";") for word in line.split()[1:]} - {"close"}
    for unit in (ROOT / "stdlib").glob("*/src/*/*.meo"):
        names.update(re.findall(r'^extern "C" [^(;\n]*?\b(\w+)\s*\(',
                                unit.read_text(encoding="utf-8"), re.MULTILINE))
    for directory in ("compiler", "scripts"):
        for path in (ROOT / directory).rglob("*"):
            if path.suffix in (".h", ".c", ".py") and path != embed_basic.HEADER:
                try:
                    check_core(path.read_text(encoding="utf-8"), names)
                except ValueError as error:
                    raise ValueError(f"{path}: {error}") from error
    for path in (ROOT / "stdlib").glob("*/meo.toml"):
        check_native(embed_basic.tomllib.loads(path.read_text(encoding="utf-8")).get("native", {}))
    if embed_basic.HEADER.read_bytes() != embed_basic.render().encode():
        raise ValueError("stale embedded snapshot")
    reject(check_core, 'if (equal(name, "connectAsync")) return 1;', names)
    reject(check_core, "meoNetNewOperation(call)", names)
    reject(check_core, 'call("meoChildStart")', names)
    reject(check_native, {"readiness": legacy})
    reject(check_native, {"public_methods": ["hidden"]})
    reject(check_contract, source.replace("query TcpListener", "query Missing"), legacy)
    print("PASS provider boundary, snapshot parity and six negative controls", flush=True)
    if args.cc:
        legacy_probe(args.cc.resolve())


if __name__ == "__main__":
    main()
