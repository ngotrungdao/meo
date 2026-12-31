"""Exercise an installed diagnostic Workbench on a disposable mobile target."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import re
import subprocess
import tempfile
import time

ROOT = TESTS.parent
APP = "org.meo.workbench"
ACTIVITY = APP + "/org.libsdl.app.WorkbenchActivity"


def wait_for(description, sample, ready, stable=1):
    deadline = time.monotonic() + 20
    hits = 0
    while True:
        value = sample()
        hits = hits + 1 if ready(value) else 0
        if hits >= stable:
            return value
        if time.monotonic() >= deadline:
            raise RuntimeError(f"timeout waiting for {description}\n{value[-1800:]}")
        time.sleep(0.25)


def keyboard_ready(state):
    # API 37 can report a show request before Gboard has a visible input
    # view. Require the SDL connection and a settled keyboard window too.
    return all(flag in state for flag in (
        "mInputShown=true", "mServedConnecting=false", "mIsInputViewShown=true",
        "mWindowVisible=true", "mInShowWindow=false",
        "connection=org.libsdl.app.WorkbenchActivity$Composition"))


def run(*args, timeout=45):
    return subprocess.check_output(args, text=True, timeout=timeout).strip()


def verify(log):
    # Check application state in order, independently of UI automation success.
    steps = [
        "start", "event=8 page=0 bytes=9 count=0", "event=18 page=0 bytes=9 count=1",
        "event=13 page=2 bytes=9 count=1 payload=1", "event=12 page=2 bytes=11 count=1 payload=2",
        "event=12 page=2 bytes=13 count=1", "event=18 page=2 bytes=26 count=1",
        "event=18 page=0 bytes=26 count=1", "event=4 page=0 bytes=26 count=1",
        "event=9 page=0 bytes=26 count=1", "event=8 page=0 bytes=26 count=1",
        "event=18 page=0 bytes=26 count=2", "closed managed=0 native=0",
    ]
    if log.splitlines().count("start") != 1 or "count=3" in log:
        raise RuntimeError(log)
    tail = log
    for expected in steps:
        _, found, tail = tail.partition(expected)
        if not found:
            raise RuntimeError(f"missing {expected!r} in sequence\n{log}")
    print("PASS composition, UTF-8 commit, software keys, clipboard, rotation, resume and teardown")


def android(adb, device):
    if not re.fullmatch(r"emulator-\d+", device):
        raise ValueError("use a disposable Android Emulator")
    prefix = [adb, "-s", device]

    def shell(*args):
        return run(*prefix, "shell", *args)

    if "1080x2400" not in shell("wm", "size") or "latin" not in shell("settings", "get", "secure", "default_input_method"):
        raise RuntimeError("requires Medium Phone portrait, 1080x2400 and US Gboard")
    if ACTIVITY in shell("dumpsys activity activities | grep mResumedActivity || true"):
        raise RuntimeError("close the previous workbench first")
    original = shell("settings get secure show_ime_with_hard_keyboard")
    rotation = shell("cmd window user-rotation")
    if rotation != "free":
        raise RuntimeError("enable auto-rotation first")

    def events(pid):
        log = run(*prefix, "logcat", "-d", "--pid=" + pid, "-v", "raw", "-s", "MeoWorkbench:I")
        # A header or a lone start marker may be all that is available
        # before the first SDL focus event.
        start = re.search(r"^start$", log, re.M)
        return log[start.start():] if start else ""

    def launch(extra="", previous=""):
        shell("am start -W -n " + ACTIVITY + extra)
        pid = wait_for("new Workbench process", lambda: shell("pidof " + APP + " || true"),
                       lambda value: value.isdecimal() and value != previous)
        wait_for("focused Workbench", lambda: events(pid),
                 lambda log: log.rfind("event=8 ") > log.rfind("event=9 "), stable=4)
        return pid

    def expect(marker):
        wait_for(marker, lambda: events(pid), lambda log: marker in log)

    def ime():
        return shell("dumpsys input_method | grep -E "
                     "'mInputShown=|mServedConnecting=|mIsInputViewShown=|mWindowVisible=|mServedInputConnection='")

    def keyboard():
        wait_for("connected, visible Gboard", ime, keyboard_ready, stable=2)

    def hidden():
        wait_for("keyboard dismissal", ime,
                 lambda state: "mInputShown=false" in state and "mWindowVisible=true" not in state,
                 stable=2)

    def rotate(turns):
        before = events(pid).count("event=4 ")
        shell("cmd window user-rotation lock", str(turns))
        orientation = f"mCurrentRotation=ROTATION_{turns * 90}"
        wait_for(orientation, lambda: shell("dumpsys window displays | grep mCurrentRotation"),
                 lambda state: orientation in state, stable=2)
        wait_for("resized Workbench", lambda: events(pid),
                 lambda log: log.count("event=4 ") > before)

    try:
        shell("settings put secure show_ime_with_hard_keyboard 1")
        pid = launch(" --ez WB_MARK true")
        shell("input tap 240 410")
        expect("event=18 page=0 bytes=9 count=1")
        shell("input tap 635 187")
        expect("event=12 page=2 bytes=11 count=1 payload=2")
        keyboard()
        shell("input tap 485 390")
        expect("event=20 page=2 bytes=11 count=1")
        keyboard()
        # A stationary press has distinct down/up times. Wait for the first
        # letter to reach Workbench before pressing space. Gboard may hold
        # it in marked text until space commits the word.
        shell("input swipe 325 2025 325 2025 90")
        wait_for("letter commit or composition", lambda: events(pid),
                 lambda log: re.search(r"event=12 page=2 bytes=12 count=1|"
                                       r"event=13 page=2 bytes=11 count=1 payload=[1-9]",
                                       log.partition("event=12 page=2 bytes=11 count=1 payload=2")[2]))
        keyboard()
        shell("input swipe 572 2180 572 2180 90")
        expect("event=12 page=2 bytes=13 count=1")
        shell("input keyevent KEYCODE_BACK")
        hidden()
        shell("input tap 485 390")
        keyboard()
        shell("input tap 265 550; sleep 0.5; input tap 775 550")
        expect("event=18 page=2 bytes=26 count=1")
        shell("input tap 215 184")
        hidden()
        rotate(1)
        rotate(0)
        shell("input keyevent KEYCODE_HOME")
        expect("event=9 page=0 bytes=26 count=1")
        shell("am start -W -n " + ACTIVITY)
        wait_for("resumed Workbench", lambda: events(pid),
                 lambda log: log.rfind("event=8 page=0 bytes=26 count=1") > log.rfind("event=9 "),
                 stable=4)
        shell("input tap 240 410")
        expect("event=18 page=0 bytes=26 count=2")
        shell("input tap 530 815")
        expect("closed managed=0 native=0")
        verify(events(pid))
        pid = launch(previous=pid)
        shell("input tap 240 410")
        expect("event=18 page=0 bytes=9 count=1")
        shell("input tap 530 815")
        expect("closed managed=0 native=0")
        verify_restart(events(pid))
    finally:
        shell("cmd window user-rotation free")
        if original == "null":
            shell("settings delete secure show_ime_with_hard_keyboard")
        else:
            shell("settings put secure show_ime_with_hard_keyboard", original)


def verify_restart(log):
    if ("event=8 page=0 bytes=9 count=0" not in log or "event=18 page=0 bytes=9 count=1" not in log
            or "closed managed=0 native=0" not in log or re.search(r"event=(12|13|15|16) |page=2 |count=2 ", log)):
        raise RuntimeError(log)
    print("PASS clean restart, fresh input state and second shutdown")


def ios(device):
    data = Path(run("xcrun", "simctl", "get_app_container", device, APP, "data"))
    log = data / "Documents/workbench.log"
    start = log.stat().st_size if log.exists() else 0
    with tempfile.TemporaryDirectory() as derived:
        subprocess.run(["xcodebuild", "-project", ROOT / "meow/applications/workbench/mobile/uitest/Keyboard.xcodeproj",
                        "-scheme", "Keyboard", "-destination", "platform=iOS Simulator,id=" + device,
                        "-derivedDataPath", derived, "-parallel-testing-enabled", "NO", "test"], check=True, timeout=240)
    events = log.read_bytes()[start:].decode()
    if "event=23 " not in events or "event=22 " not in events:
        raise RuntimeError(events)
    verify(events)
    verify_restart(events.partition("restart native=0")[2])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--emulator")
    target.add_argument("--simulator")
    parser.add_argument("--adb", default="adb")
    args = parser.parse_args()
    if args.emulator:
        android(args.adb, args.emulator)
    else:
        ios(args.simulator)
