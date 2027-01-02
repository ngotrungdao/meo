#!/usr/bin/env python3
"""Install the Meo VSIX and stop on a Meo breakpoint in a real VS Code host."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import shutil
import subprocess
import sys
from tests.tooling.editor.vscode_host import editor_workspace


from tests.tooling.editor.vscode_host import default_code, install_profile, run_host, retain_report

ROOT = TESTS.parent
SOURCE = """module editor_host;
import std.process as p;

class Sample { int64 numberValue; constructor(int64 inputValue) { this.numberValue = inputValue; } }
class Badge {
    int64 numberValue;
    constructor(int64 codeValue) { this.numberValue = codeValue; }
}
class BadgeCase { embed List<embed Badge> badges = new List<embed Badge>(); }
int64 touch(int64 inputValue) {
    string labelValue = "雪";
    own Sample sample = new Sample(inputValue);
    own Badge badgeOwner = new Badge(42);
    weak Badge badge = &badgeOwner;
    own BadgeCase display = new BadgeCase();
    display.badges = new List<embed Badge>();
    display.badges?.add(new Badge(23));
    weak Badge selected = display.badges?.[0];
    own List<embed Badge> direct = new List<embed Badge>();
    direct.add(new Badge(27));
    weak Badge other = &direct[0];
    NativePtr mut = null;
    NativeConstPtr constValue = null;
    int64 balance = 41;
    try { balance = (0o25 << 1) & 0xFF; } finally { balance = balance + 0; }
    outer: while (true) {
        while (true) {
            break outer;
        }
    }
    int64 valueData = inputValue + 1;
    return valueData;
}

void main() {
    if (p.argumentCount() != 3) { return; }
    if (p.argumentAt(0) != "two words") { return; }
    if (p.argumentAt(1) != "Bình") { return; }
    if (p.argumentAt(2) != "") { return; }
    own Task<void> park = async {
        own Badge parked = new Badge(57);
        weak Badge parkedView = &parked;
        own Map<string, int64> valuesOwner = new Map<string, int64>();
        valuesOwner.insert("parked", 91);
        int64 waitingValue = 17;
        yield();
    };
    yield();
    int64 resultValue = touch(1);
    await park;
    if (resultValue == 999) {
        return;
    }
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--code", type=Path)
    parser.add_argument("--vsix", type=Path, help="Install this exact staged extension")
    parser.add_argument("--evidence", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    code = args.code.resolve() if args.code else default_code()
    if not code or not Path(code).is_file():
        print("Meo extension-host test requires the VS Code CLI",
              file=sys.stderr)
        return 2
    work = editor_workspace("meo-vscode-host-")
    try:
        result = subprocess.run([str(compiler), "create", "cli", "editor_host"],
                                cwd=work, capture_output=True, text=True)
        if result.returncode:
            raise RuntimeError("create failed: " + result.stderr)
        project = (work / "editor_host").resolve()
        source = project / "src" / "editor_host" / "main.meo"
        roots = "".join(f"    own Badge padOwner{i} = new Badge({i});\n"
                        f"    weak Badge pad{i} = &padOwner{i};\n" for i in range(34))
        program = SOURCE.replace("    outer:", roots + "    outer:")
        program = program.replace('module editor_host;',
                                  'module editor_host;\nimport std.filesystem as fs;', 1).replace(
            'void main() {', 'void main() {\n    fs.writeText("launched.txt", "phase42");', 1)
        source.write_text(program, encoding="utf-8")
        tests = project / "src/editor_host_test/main.meo"
        tests.parent.mkdir()
        tests.write_text("""module editor_host_test;
import std.console { print };
public bool test_pass() {
    print("test host");
    return true;
}
public bool test_false() { return false; }
""", encoding="utf8")
        breakpoint_line = next(index for index, line in enumerate(
            program.splitlines(), 1) if "break outer;" in line)

        profile = install_profile(code, work, args.vsix)
        report = work / "extension-host-report.json"
        environment = os.environ.copy()
        environment.update({
            "MEO_TEST_COMPILER": str(compiler),
            "MEO_TEST_PROJECT": str(project),
            "MEO_DEBUG_OWNERSHIP": "1",
            "MEO_TEST_SOURCE": str(source),
            "MEO_TEST_BREAKPOINT_LINE": str(breakpoint_line),
            "MEO_EXTENSION_HOST_REPORT": str(report),
        })
        host_args = [
            *profile,
            "--extensionTestsPath", str(ROOT / "tests/vscode/extension_host_test.js"),
            "--disable-workspace-trust", "--skip-welcome", "--skip-release-notes",
            "--disable-updates", "--disable-gpu", "--wait", "--new-window", str(project),
        ]
        result = run_host(code, host_args, environment, report, 180)
        if not result.get("taskInspection"):
            raise RuntimeError("missing suspended task inspection evidence")
        print("PASS installed Meo tasks scope, parked scalar, weak and strong fields, map entry")
        if not result.get("testExplorer"):
            raise RuntimeError("missing Test Explorer acceptance evidence")
        print("PASS installed Test Explorer discovery, edits, run, cancel, rerun and debug")
        print("PASS Meo VS Code extension-host acceptance")
        print("stopped on Meo source frame at editor_host.touch:" + str(breakpoint_line))
        print("continued and terminated the debug session")
        assert result.get('sourceContracts') == 6, result
        retain_report(code, compiler, args.vsix, report, args.evidence)
        shutil.rmtree(work)
    except BaseException:
        print("extension-host evidence retained at " + str(work),
              file=sys.stderr)
        raise
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
