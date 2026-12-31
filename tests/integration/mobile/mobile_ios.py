"""SDK feasibility test. Build SDK-specific archives, link Swift and run Simulator only."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import plistlib
import subprocess
import tempfile
import time
import uuid
from tests.integration.mobile.mobile import ROOT, build, run


def launch(app, identifier, work):
    def sim(*args):
        return run("xcrun", "simctl", *args, cwd=work)
    devices = json.loads(sim("list", "devices", "available", "--json"))["devices"]
    device = next(d for rt, group in devices.items() if "SimRuntime.iOS-" in rt
                  for d in group if d["name"].startswith("iPhone") and d["state"] == "Shutdown")
    udid = device["udid"]
    sim("boot", udid)
    try:
        sim("bootstatus", udid, "-b")
        sim("spawn", udid, work / "iphonesimulator/objc")
        print("PASS standalone Objective-C consumer", flush=True)
        for name in ("consumer", "faults"):
            result = run("xcrun", "simctl", "spawn", udid, work / name,
                         cwd=work, show_stderr=name == "consumer")
            if ((name == "consumer" and result != "shared OK") or
                    (name == "faults" and not result.endswith("zero live blocks and bytes, clean retry"))):
                raise RuntimeError(result)
            print(result, flush=True)
        sim("install", udid, app)
        try:
            container = Path(sim("get_app_container", udid, identifier, "data"))
            passed = container / "Documents/passed"
            def wait_for(marker):
                for _ in range(60):
                    if marker.is_file():
                        return
                    time.sleep(0.5)
                raise RuntimeError("missing lifecycle marker " + marker.name)

            for attempt in range(2):
                passed.unlink(missing_ok=True)
                sim("launch", udid, identifier)
                try:
                    wait_for(passed)
                    if attempt == 0:
                        sim("launch", udid, "com.apple.Preferences")
                        wait_for(passed.with_name("paused"))
                        sim("launch", udid, identifier)
                        resumed = passed.with_name("resumed")
                        wait_for(resumed)
                        if resumed.read_bytes() != passed.read_bytes():
                            raise RuntimeError("incorrect restored result")
                    if passed.read_text() != r'["M\u00e9o",42]':
                        raise RuntimeError("wrong Swift output")
                finally:
                    sim("terminate", udid, identifier)
            print("PASS Swift, Objective-C, exception, persistence, background, resume and restart", flush=True)
        finally:
            sim("uninstall", udid, identifier)
    finally:
        sim("shutdown", udid)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve()
    src = ROOT / "meow/applications/ios_consumer"
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp).resolve()
        bundle = build(compiler, work, True)
        headers = work / "headers"
        headers.mkdir()
        (headers / "shared.h").write_bytes((bundle / "shared.h").read_bytes())
        xc = work / "Shared.xcframework"
        inputs = []
        targets = {}
        for sdk, suffix in [("iphoneos", ""), ("iphonesimulator", "-simulator")]:
            folder = work / sdk
            folder.mkdir()
            sdkpath = run("xcrun", "--sdk", sdk, "--show-sdk-path", cwd=work)
            target = "arm64-apple-ios15.0" + suffix
            options = ["-target", target, "-isysroot", sdkpath]
            run("xcrun", "clang", *options, "-DMEO_LIBRARY_RUNTIME", "-c", work / "unit.c",
                "-o", "unit.o", cwd=folder)
            run("xcrun", "ar", "rcs", "libshared.a", "unit.o", cwd=folder)
            inputs.extend(["-library", folder / "libshared.a", "-headers", headers])
            targets[bool(suffix)] = (folder, sdkpath, target)
        run("xcodebuild", "-create-xcframework", *inputs, "-output", xc, cwd=work)
        entries = plistlib.loads((xc / "Info.plist").read_bytes())["AvailableLibraries"]
        if len(entries) != 2:
            raise RuntimeError(entries)
        for simulator, (folder, sdkpath, target) in targets.items():
            entry, = [e for e in entries if e["SupportedPlatform"] == "ios" and
                      ("simulator" == e.get("SupportedPlatformVariant")) == simulator and
                      e["SupportedArchitectures"] == ["arm64"]]
            part = xc / entry["LibraryIdentifier"]
            lib = part / entry["LibraryPath"]
            include = part / entry["HeadersPath"]
            run("xcrun", "clang", "-target", target, "-isysroot", sdkpath, "-I", include,
                "-c", src / "Check.m", "-o", "check.o", cwd=folder)
            run("xcrun", "clang", "-target", target, "-isysroot", sdkpath, "-I", include,
                "-DMEO_OBJC_STANDALONE", src / "Check.m", lib, "-o", "objc", cwd=folder)
            app = folder / "Consumer.app"
            app.mkdir()
            run("xcrun", "swiftc", "-parse-as-library", "-sdk", sdkpath, "-target", target,
                "-import-objc-header", src / "Bridge.h", "-I", include, src / "Consumer.swift",
                "check.o", lib, "-o", app / "Consumer", cwd=folder)
            metadata = run("xcrun", "vtool", "-show-build", app / "Consumer", cwd=folder)
            platform = "IOSSIMULATOR" if simulator else "IOS"
            if (not any(line.split() == ["platform", platform] for line in metadata.splitlines())
                    or not any(line.split() == ["minos", "15.0"] for line in metadata.splitlines())):
                raise RuntimeError(metadata)
            print("PASS link", target, lib.stat().st_size, flush=True)
            if not simulator:
                continue
            # Run the ordinary XCFramework consumer before the instrumented app.
            fixtures = ROOT / "tests"
            (work / "unit.c").rename(work / "program.c")
            opts = ["-target", target, "-isysroot", sdkpath, "-I", include, "-I", work]
            run("xcrun", "clang", *opts, fixtures / "memory/allocations/providers/shared_ledger.c",
                fixtures / "integration/mobile/providers/shared_fault.c", "-o", work / "faults", cwd=folder)
            run("xcrun", "clang", *opts, ROOT / "meow/applications/shared_library/consumer.c",
                lib, "-o", work / "consumer", cwd=folder)
            wrong = subprocess.run(["xcrun", "clang", "-target", target, "-isysroot", sdkpath,
                                    "-dynamiclib", "check.o", targets[False][0] / "libshared.a",
                                    "-o", "wrong.dylib"], cwd=folder, capture_output=True, timeout=60)
            if not wrong.returncode or b"simulator" not in wrong.stderr.lower():
                raise RuntimeError(wrong.stderr)
            identifier = "org.meo.test" + uuid.uuid4().hex
            (app / "Info.plist").write_bytes(plistlib.dumps(dict(
                CFBundleExecutable="Consumer", CFBundleIdentifier=identifier, CFBundleName="Consumer",
                CFBundleVersion="1", CFBundlePackageType="APPL", MinimumOSVersion="15.0",
                CFBundleSupportedPlatforms=["iPhoneSimulator"], UIDeviceFamily=[1], UILaunchScreen={})))
            launch(app, identifier, work)
            run("xcrun", "clang", *opts, "-c", fixtures / "integration/mobile/providers/shared_ui_ledger.c",
                "-o", "tracked.o", cwd=folder)
            run("xcrun", "swiftc", "-parse-as-library", "-sdk", sdkpath, "-target", target,
                "-import-objc-header", src / "Bridge.h", "-I", include, src / "Consumer.swift",
                "check.o", "tracked.o", "-o", app / "Consumer", cwd=folder)
            launch(app, identifier, work)
            print("PASS Simulator UI ledger zero after each context", flush=True)


if __name__ == "__main__":
    main()
