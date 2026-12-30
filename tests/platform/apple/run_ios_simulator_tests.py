#!/usr/bin/env python3
"""Build, install, and launch a Meo app on an iOS Simulator."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import json
import os
import plistlib
import uuid
import subprocess
import tempfile
import time


FIXTURE = TESTS / "platform/apple/runtime/ios_simulator_smoke.meo"


def run(command, cwd, env=None, timeout=180):
    result = subprocess.run([str(value) for value in command], cwd=cwd, env=env,
                            capture_output=True, text=True, timeout=timeout)
    if result.returncode:
        raise RuntimeError(f"{command}: exit {result.returncode}\n{result.stdout}{result.stderr}")
    return result


def launch_with_console(device, bundle_id, cwd):
    command = ["xcrun", "simctl", "launch", "--console",
               "--terminate-running-process", device, bundle_id]
    terminate = ["xcrun", "simctl", "terminate", device, bundle_id]
    with tempfile.TemporaryFile() as stdout_file, tempfile.TemporaryFile() as stderr_file:
        def contents(stream):
            return os.pread(stream.fileno(), os.fstat(stream.fileno()).st_size, 0).decode(
                "utf-8", errors="replace")

        process = subprocess.Popen(command, cwd=cwd, stdout=stdout_file, stderr=stderr_file)
        try:
            deadline = time.monotonic() + 120
            while True:
                stdout = contents(stdout_file)
                lines = stdout.splitlines()
                if "42" in lines and "7" in lines:
                    break
                if process.poll() is not None:
                    raise RuntimeError(f"{command}: exit {process.returncode}\n"
                                       f"{stdout}{contents(stderr_file)}")
                if time.monotonic() >= deadline:
                    raise RuntimeError(f"{command}: timed out waiting for lifecycle output\n"
                                       f"{stdout}{contents(stderr_file)}")
                time.sleep(0.2)
            return stdout
        finally:
            try:
                if process.poll() is None:
                    terminated = subprocess.run(terminate, cwd=cwd, capture_output=True,
                                                text=True, timeout=60)
                    if terminated.returncode:
                        raise RuntimeError(f"{terminate}: exit {terminated.returncode}\n"
                                           f"{terminated.stdout}{terminated.stderr}\n"
                                           f"{contents(stdout_file)}{contents(stderr_file)}")
                    process.wait(timeout=30)
                if process.returncode:
                    raise RuntimeError(f"{command}: exit {process.returncode}\n"
                                       f"{contents(stdout_file)}{contents(stderr_file)}")
            finally:
                if process.poll() is None:
                    process.kill()
                    process.wait(timeout=10)


def main():
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--clang", type=Path, required=True)
    args = parser.parse_args()
    compiler, clang = args.compiler.resolve(), args.clang.resolve()
    sdk = run(["xcrun", "--sdk", "iphonesimulator", "--show-sdk-path"], Path.cwd()).stdout.strip()
    if not Path(sdk).is_dir():
        raise RuntimeError(f"iOS Simulator SDK not found: {sdk}")
    env = dict(os.environ, MEO_CLANG=str(clang), MEO_IOS_SIMULATOR_SDK=sdk)
    devices = json.loads(run(["xcrun", "simctl", "list", "devices", "available", "--json"],
                             Path.cwd()).stdout)["devices"]
    selected = next(((runtime, device) for runtime, entries in devices.items()
                     if runtime.startswith("com.apple.CoreSimulator.SimRuntime.iOS-")
                     for device in entries
                     if device.get("isAvailable") and device.get("name", "").startswith("iPhone")), None)
    if not selected:
        raise RuntimeError("no available iPhone Simulator device/runtime was found")
    _, device = selected
    booted_here = device.get("state") != "Booted"

    with tempfile.TemporaryDirectory(prefix="meo-ios-simulator-") as directory:
        root = Path(directory)
        source = root / "ios-simulator-smoke.meo"
        header = root / "ios_uikit_probe.h"
        native_source = root / "ios_uikit_probe.m"
        app = root / "ios-simulator-smoke.app"
        source.write_text(FIXTURE.read_text(encoding="utf-8"), encoding="utf-8")
        header.write_text("#include <stdint.h>\nint64_t meo_uikit_probe(void);\n", encoding="utf-8")
        native_source.write_text(
            '#import <UIKit/UIKit.h>\n#include "ios_uikit_probe.h"\n'
            "int64_t meo_uikit_probe(void) { return [UIApplication class] ? 42 : 0; }\n",
            encoding="utf-8")
        command = [compiler, "--target", "ios-arm64-simulator", "--c-header", header]
        missing_provider = subprocess.run([str(value) for value in command + [source]],
                                          cwd=root, env=env, capture_output=True,
                                          text=True, timeout=180)
        if missing_provider.returncode == 0 or app.exists():
            raise RuntimeError("iOS native declaration linked without a provider")
        command += ["--native-source", native_source, source]
        app.mkdir()
        malformed = app / "Info.plist"
        malformed.write_bytes(b"invalid bundle")
        refused = subprocess.run(command, cwd=root, env=env, text=True, capture_output=True, timeout=180)
        if (not refused.returncode or "refusing to replace non-Meo app bundle" not in refused.stderr
                or malformed.read_bytes() != b"invalid bundle"):
            raise RuntimeError("malformed app was not preserved: " + refused.stderr)
        malformed.unlink()
        app.rmdir()
        run(command, root, env=env)
        run(command, root, env=env)
        if not app.is_dir():
            raise RuntimeError(f"compiler did not create an app bundle: {app}")
        with (app / "Info.plist").open("rb") as stream:
            info = plistlib.load(stream)
        if (info.get("CFBundleIdentifier") != "com.meo.ios-simulator-smoke" or
                info.get("MinimumOSVersion") != "15.0" or
                info.get("CFBundleSupportedPlatforms") != ["iPhoneSimulator"]):
            raise RuntimeError(f"unexpected iOS app metadata: {info!r}")

        # Keep the installed test distinct from any pre-existing smoke app.
        info["CFBundleIdentifier"] += "-" + uuid.uuid4().hex
        (app / "Info.plist").write_bytes(plistlib.dumps(info))
        run(["codesign", "--force", "--deep", "--sign", "-", "--timestamp=none", app], root)
        try:
            if booted_here:
                run(["xcrun", "simctl", "boot", device["udid"]], root)
            run(["xcrun", "simctl", "bootstatus", device["udid"], "-b"], root)
            run(["xcrun", "simctl", "install", device["udid"], app], root)
            try:
                output = launch_with_console(device["udid"], info["CFBundleIdentifier"], root)
            finally:
                run(["xcrun", "simctl", "uninstall", device["udid"], info["CFBundleIdentifier"]], root)
            lines = output.splitlines()
            if "42" not in lines or "7" not in lines or lines.index("42") >= lines.index("7"):
                raise RuntimeError(f"simulator app missed lifecycle output: {output!r}")
        finally:
            if booted_here:
                run(["xcrun", "simctl", "shutdown", device["udid"]], root)
    print("PASS arm64 iOS Simulator app build, install, launch, and output")


if __name__ == "__main__":
    main()
