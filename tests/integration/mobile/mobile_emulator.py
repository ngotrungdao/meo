"""Use a disposable AVD or an explicitly selected, already running emulator."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import time
import zipfile
import uuid


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", type=Path, required=True)
    parser.add_argument("--avd", required=True)
    parser.add_argument("--serial", help="borrow this running emulator and leave it running")
    parser.add_argument("--apk", type=Path, required=True)
    parser.add_argument("--ledger", action="store_true", help="require the diagnostic UI library")
    parser.add_argument("--vectors", type=Path, help="optional x86_64 NDK vector directory")
    args = parser.parse_args()
    with zipfile.ZipFile(args.apk) as apk:
        for arch in ["x86_64", "arm64-v8a"]:
            for lib in ["shared", "bridge"]:
                apk.getinfo(f"lib/{arch}/lib{lib}.so")
            tracked = b"shared_checked_destroy_impl" in apk.read(f"lib/{arch}/libshared.so")
            if tracked != args.ledger:
                raise RuntimeError(f"unexpected {arch} allocation instrumentation")
    ext = ".exe" if os.name == "nt" else ""
    adb = args.sdk / "platform-tools" / ("adb" + ext)
    emulator = args.sdk / "emulator" / ("emulator" + ext)
    serial = args.serial or "emulator-5580"
    if not serial.startswith("emulator-") or not serial[9:].isdigit():
        parser.error("only a local emulator serial is allowed")
    package = "org.meo.shared"
    def command(*parts, check=True, timeout=15):
        return subprocess.run(parts, text=True, capture_output=True, check=check,
                              timeout=timeout, encoding="utf8", errors="replace").stdout.strip()
    def device(*parts, **kwargs):
        return command(adb, "-s", serial, *parts, **kwargs)
    devices = {line.split()[0] for line in command(adb, "devices").splitlines()[1:] if line.strip()}
    if (bool(args.serial) != (serial in devices) or
            args.avd not in command(emulator, "-list-avds").splitlines()):
        raise RuntimeError("occupied test port or missing AVD")
    with tempfile.TemporaryFile() as log:
        proc = None if args.serial else subprocess.Popen([emulator, "-avd", args.avd, "-port", "5580", "-read-only",
                                 "-no-window", "-no-snapshot", "-no-audio", "-no-boot-anim",
                                 "-gpu", "swiftshader", "-cores", "2", "-memory", "2048"],
                                stdout=log, stderr=log)
        owned = installed = False
        try:
            end = time.monotonic() + 180
            while time.monotonic() < end and (proc is None or proc.poll() is None):
                if device("shell", "getprop", "sys.boot_completed", check=False) == "1":
                    break
                time.sleep(2)
            else:
                raise RuntimeError("AVD not ready")
            owned = device("emu", "avd", "name").splitlines()[:1] == [args.avd]
            packages = device("shell", "pm", "list", "packages", "-u", package)
            if not owned or "package:" + package in packages.splitlines():
                raise RuntimeError("unexpected emulator or app already present")
            print("Android", device("shell", "getprop", "ro.build.version.sdk"),
                  device("shell", "getprop", "ro.product.cpu.abi"), flush=True)
            if args.vectors:
                remote = "/data/local/tmp/meo_" + uuid.uuid4().hex
                device("shell", "mkdir", remote)
                try:
                    for lib in ("libinputs.so", "libshared.so"):
                        device("push", args.vectors / lib, remote + "/" + lib)
                    for name, expected in [("documents", "42"), ("wave", "wave-ok"),
                                           ("unavailable", "unavailable"), ("protocol", "offline"),
                                           ("trust", "OpenSSL 3 unavailable, two channels released"),
                                           ("inputs", ""), ("consumer", "shared OK"), ("faults", None)]:
                        path = remote + "/" + name
                        try:
                            device("push", args.vectors / name, path)
                            device("shell", "chmod", "700", path)
                            actual = device("shell", path + (" 2>&1" if name == "consumer" else ""))
                            if name == "faults":
                                if not actual.endswith("zero live blocks and bytes, clean retry"):
                                    raise RuntimeError(actual)
                                print(actual.splitlines()[-1], flush=True)
                            elif name == "consumer" and actual.endswith(expected):
                                print(actual, flush=True)
                            elif actual != expected:
                                raise RuntimeError(name + " output mismatch: " + actual)
                            print("PASS shell", name, flush=True)
                        finally:
                            device("shell", "rm", "-f", path)
                finally:
                    device("shell", "rm", "-f", remote + "/libinputs.so", remote + "/libshared.so")
                    device("shell", "rmdir", remote)
            if "Success" not in device("install", "-R", "-t", args.apk.resolve(), timeout=60):
                raise RuntimeError("installation failed")
            installed = True
            device("shell", "am", "start", "-W", "-n", package + "/.MainActivity", timeout=45)
            for _ in range(20):
                pid = device("shell", "pidof", package, check=False)
                if pid.isdigit() and "shared OK" in device("logcat", "-d", "--pid", pid, "-s", "MeoShared:I"):
                    print("PASS Kotlin/Java JNI, exception, UTF-8, sandbox, recreation")
                    if args.ledger:
                        print("PASS Android UI ledger zero after each context")
                    break
                time.sleep(1)
            else:
                raise RuntimeError("missing application marker\n" +
                                   device("logcat", "-d", "-t", "80", "-s", "AndroidRuntime:E"))
        except Exception as exc:
            if isinstance(exc, subprocess.CalledProcessError):
                print(exc.stdout, exc.stderr)
            log.seek(0)
            print(log.read()[-1400:].decode(errors="replace"))
            raise
        finally:
            try:
                if installed and "Success" not in device("uninstall", package):
                    raise RuntimeError("uninstall failed")
            finally:
                if proc is not None:
                    try:
                        if owned or (proc.poll() is None and device("emu", "avd", "name", check=False).splitlines()[:1] == [args.avd]):
                            owned = True
                            device("emu", "kill", check=False)
                        if proc.poll() is None and not owned:
                            proc.terminate()
                        proc.wait(timeout=30)
                    finally:
                        if proc.poll() is None:
                            proc.kill()
                            proc.wait(timeout=10)


if __name__ == "__main__":
    main()
