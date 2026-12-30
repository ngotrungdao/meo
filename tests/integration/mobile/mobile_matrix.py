"""Classify installed imports and link an offline HTTP fixture without opening sockets."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import os
import re
import subprocess
import tempfile
from tests.integration.mobile.mobile import ROOT, run
from tests.stdlib.network.loopback_tests import audit


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--ndk", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    packages = compiler.parent / "stdlib"
    env = os.environ.copy()
    if args.ndk:
        target = "android-x86_64"
        env["MEO_CLANG"] = str(args.ndk.resolve() /
            "toolchains/llvm/prebuilt/linux-x86_64/bin/x86_64-linux-android35-clang")
    else:
        target = "ios-arm64-simulator"
        env["MEO_CLANG"] = "/usr/bin/clang"
        env["MEO_IOS_SIMULATOR_SDK"] = run("xcrun", "--sdk", "iphonesimulator",
                                           "--show-sdk-path", cwd=ROOT)
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        trust = ROOT / "tests/integration/mobile/providers/mobile_trust.c"
        libs = ["-ldl"] if args.ndk else ["-fblocks", "-framework", "Network",
                                        "-framework", "Security", "-framework", "CoreFoundation"]
        run("/usr/bin/clang", "-I", packages, trust, *libs, "-o", "trust", cwd=root)
        print("PASS host", run(root / "trust", cwd=root))
        if not args.ndk:
            for sdk, suffix in [("iphoneos", ""), ("iphonesimulator", "-simulator")]:
                sysroot = run("xcrun", "--sdk", sdk, "--show-sdk-path", cwd=root)
                p = subprocess.run(["/usr/bin/clang", "-target", "arm64-apple-ios15.0" + suffix,
                                    "-isysroot", sysroot, "-fblocks", "-fsyntax-only",
                                    "-I", packages, trust], cwd=root, text=True,
                                   capture_output=True, timeout=60)
                if p.returncode:
                    errors = [s for s in p.stderr.splitlines() if "error:" in s]
                    provider = packages / "tls/native/macos/provider.h"
                    imports = {i for i, line in enumerate(provider.read_text().splitlines(), 1)
                               if "SecExternal" in line or "SecItemImport(" in line}
                    locations = [re.search(r"/tls/native/macos/provider\.h:(\d+):", s)
                                 for s in errors]
                    if (not any("SecItemImport" in s for s in errors) or
                            not all(m and int(m[1]) in imports for m in locations)):
                        raise RuntimeError(p.stderr)
                    print("UNSUPPORTED", sdk, "custom root import", errors[0])
                else:
                    print("PASS", sdk, "trust syntax only")
        def check(name, source, task_probe=False):
            file = root / (name + ".meo")
            file.write_text(source, encoding="utf8")
            p = subprocess.run([compiler, "--target", target, file], cwd=root, env=env,
                               text=True, capture_output=True, timeout=120)
            if p.returncode:
                if task_probe and args.ndk and all(symbol in p.stderr for symbol in
                                                   ("getcontext", "makecontext", "swapcontext")):
                    print("UNSUPPORTED", target, "task stacks", p.stderr.splitlines()[0])
                    return
                raise RuntimeError(f"{name}: {p.stderr[:1200]}")
            if task_probe:
                print("PASS task link", target)
        manifests = sorted(packages.glob("*/meo.toml"))
        if not manifests:
            raise RuntimeError("missing installed standard library")
        for manifest in manifests:
            name = manifest.parent.name
            imports = set()
            for source in (manifest.parent / "src").rglob("*.meo"):
                imports.update(re.findall(r"^import std\.(\w+)", source.read_text(encoding="utf8"), re.M))
            check("check_" + name, f"import std.{name}; void main() {{}}")
            print("PASS import", name, ",".join(sorted(imports)) or "-", flush=True)
        protocol = (ROOT / "tests/stdlib/network/loopback/protocol.meo").read_text(encoding="utf8")
        check("protocol", protocol + '\nvoid main() { protocol(); print("offline"); }\n')
        print("PASS offline HTTP link", target)
        # Use the native host for sanitized allocation failures. The mobile
        # executions of this vector are separate and have no sanitizer runtime.
        audit(compiler, root, root / "protocol.meo", True, b"offline", deny=(1, 5, 12))
        mobile = (ROOT / "tests/integration/mobile/runtime/mobile_lifetime.meo").read_text(encoding="utf8")
        check("task", mobile + "\nvoid main() { lifecycle(); }\n", task_probe=True)


if __name__ == "__main__":
    main()
