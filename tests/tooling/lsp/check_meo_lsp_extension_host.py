#!/usr/bin/env python3
"""Install the Meo VSIX and validate inline diagnostics/definition/hover in VS Code."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import shutil
import subprocess
import sys
from tests.tooling.editor.vscode_host import editor_workspace

from tests.tooling.editor.vscode_host import default_code, install_profile, run_host, retain_report
from tests.language.expression_cases import factoring_cases, rule_owner_cases


ROOT = TESTS.parent
MAIN = """module lsp_editor;

void main() {
    int64 total = add(2);
    if (total == 999) {
        return;
    }
}
"""
HELPER = """module lsp_editor;

int64 add(int64 aValue) {
    return aValue + ((0o2 >> 1) & 1);
}
"""
MAIN2 = """module lsp_editor;
import std.console as io;

void main() {
    outer: while (true) {
        while (true) { break outer; }
    }
    outer: while (false) { continue outer; }
    int64 secondValue = add(5);
    if (secondValue == 999) {
        io.print(0);
        return;
    }
}
"""
HELPER2 = """module lsp_editor;

int64 add(int64 aValue) {
    return aValue * 2;
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--code", type=Path)
    parser.add_argument("--vsix", type=Path, help="Install this exact staged extension")
    parser.add_argument("--evidence", type=Path)
    parser.add_argument("--shared-package-tool",type=Path,help="also qualify acquired Git packages and source-lock changes")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    code = args.code.resolve() if args.code else default_code()
    if not code or not Path(code).is_file():
        print("Meo LSP extension-host test requires the VS Code CLI", file=sys.stderr)
        return 2
    # macOS /var is an alias. Use the same physical path as Node's module cache.
    work = editor_workspace("meo-vscode-café-")
    try:
        result = subprocess.run([str(compiler), "create", "cli", "lsp_editor"],
                                cwd=work, capture_output=True, text=True)
        if result.returncode:
            raise RuntimeError("create failed: " + result.stderr)
        project = (work / "lsp_editor").resolve()
        source = project / "src" / "lsp_editor" / "main.meo"
        helper = project / "src" / "lsp_editor" / "helper.meo"
        source.write_bytes(MAIN.encode("utf-8"))
        helper.write_bytes(HELPER.encode("utf-8"))
        other = work / "other"
        other.mkdir()
        second_result = subprocess.run(
            [str(compiler), "create", "cli", "lsp_editor"],
            cwd=other, capture_output=True, text=True)
        if second_result.returncode:
            raise RuntimeError("second project create failed: " + second_result.stderr)
        second_project = (other / "lsp_editor").resolve()
        second_source = second_project / "src" / "lsp_editor" / "main.meo"
        second_helper = second_project / "src" / "lsp_editor" / "helper.meo"
        second_source.write_bytes(MAIN2.encode("utf-8"))
        second_helper.write_bytes(HELPER2.encode("utf-8"))
        dependency = work / "numbers"
        subprocess.run([compiler, "create", "package", "numbers"], cwd=work, check=True)
        (dependency / "src" / "numbers" / "numbers.meo").write_text(
            "module numbers;\npublic int64 plus(int64 nValue) { return nValue + 1; }\n",
            encoding="utf-8")
        with (project / "meo.toml").open("a", encoding="utf-8") as manifest:
            manifest.write('\n[dependencies]\nnumbers = { path = "../numbers" }\n')
        git_source = None
        if args.shared_package_tool:
            repository = work / "git-fixture"; repository.mkdir()
            def git(*arguments):
                subprocess.run(["git","-c","core.hooksPath=","-c","commit.gpgSign=false",*map(str,arguments)],cwd=repository,check=True,capture_output=True)
            git("init","--template=");git("config","core.autocrlf","false")
            subprocess.run([compiler,"create","package","extras"],cwd=repository,check=True)
            git("add",".");git("-c","user.name=Meo Fixture","-c","user.email=fixture@example.invalid","commit","-m","source package");git("tag","v1")
            config = work / "gitconfig"
            subprocess.run(["git","config","--file",str(config),"url."+repository.as_uri()+".insteadOf","https://editor.invalid/packages"],check=True)
            os.environ["GIT_CONFIG_GLOBAL"] = str(config)
            os.environ["MEO_PACKAGE_TOOL"] = str(args.shared_package_tool.resolve())
            os.environ["MEO_PACKAGE_CACHE"] = str(work/"package-cache")
            selected = json.loads(subprocess.check_output([compiler,"package","add","extras","--git","https://editor.invalid/packages","--tag","v1","--subdir","extras","--json"],cwd=project))
            identity = selected["sources"][0]["snapshot"]
            git_source = project / ".meo/packages" / identity / "extras/src/extras/main.meo"
            original = repository / "extras/src/extras/main.meo"
            original.write_text(original.read_text().replace("* 2","* 3"),encoding="utf8")
            git("add",".");git("-c","user.name=Meo Fixture","-c","user.email=fixture@example.invalid","commit","-m","updated source package");git("tag","-f","v1")
        subprocess.run([compiler, "update"], cwd=project, check=True)
        # Windows deletes its lock on close. POSIX locks a persistent inode.
        build = project / "build"
        if os.name == "nt" and build.is_dir():
            build.rmdir()
        elif build.is_dir():
            assert list(build.iterdir()) == [build / ".meo-build.lock"]
            assert (build / ".meo-build.lock").stat().st_size == 0
        for root in (project, second_project, dependency):
            subprocess.run([compiler, "check"], cwd=root, check=True)
        tests = project / "src" / "lsp_editor_test"
        tests.mkdir()
        (tests / "main.meo").write_text(
            "module lsp_editor_test;\npublic bool test_bad() { return missing(); }\n",
            encoding="utf-8")
        profile = install_profile(code, work, args.vsix)
        report = work / "lsp-extension-host-report.json"
        contracts = work / "source-contracts.json"
        contracts.write_text(json.dumps([
            dict(name=name, source="module lsp_editor;\n" + body + "\n", error=error)
            for name, body, error in [*factoring_cases(), *rule_owner_cases()]]), encoding="utf8")
        environment = os.environ.copy()
        environment.update({
            "MEO_TEST_COMPILER": str(compiler),
            "MEO_TEST_PROJECT": str(project),
            "MEO_TEST_MAIN": str(source),
            "MEO_TEST_HELPER": str(helper),
            "MEO_TEST_MAIN2": str(second_source),
            "MEO_TEST_HELPER2": str(second_helper),
            "MEO_EXTENSION_HOST_REPORT": str(report),
            "MEO_SOURCE_CONTRACT_CASES": str(contracts),
        })
        if git_source: environment["MEO_TEST_GIT_SOURCE"] = str(git_source)
        host_args = [
            *profile,
            "--extensionTestsPath", str(ROOT / "tests/vscode/lsp_extension_host_test.js"),
            "--disable-workspace-trust", "--skip-welcome", "--skip-release-notes",
            "--disable-updates", "--disable-gpu", "--wait", "--new-window",
        ]
        result = run_host(code, host_args, environment, report, 300)
        subprocess.run([compiler, "check"], cwd=project, check=True)
        if result.get("skippedUndo"):
            print("SKIP native Undo on locked Mac (verified edit and restoration): " +
                  ", ".join(result["skippedUndo"]))
        else:
            print("PASS native Undo for formatting, import fix and three renames")
        print("PASS Meo VS Code LSP extension-host acceptance")
        print("diagnostics, definition, typed hover, multi-root and restart recovery verified")
        assert result.get('sourceContracts') == len([*factoring_cases(), *rule_owner_cases()]), result
        assert result.get('receiverAccess'), result
        if args.shared_package_tool: assert result.get('gitPackage'), result
        retain_report(code, compiler, args.vsix, report, args.evidence)
        # Git object files are read-only on Windows; this tree is owned by this test.
        def remove_readonly(function, filename, exc):
            if not isinstance(exc[1], PermissionError):
                raise exc[1]
            os.chmod(filename, 0o600)
            function(filename)
        shutil.rmtree(work, onerror=remove_readonly)
    except BaseException:
        print("LSP extension-host evidence retained at " + str(work), file=sys.stderr)
        raise
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
