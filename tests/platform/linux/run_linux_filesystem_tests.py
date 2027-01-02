#!/usr/bin/env python3
"""Exercise POSIX filesystem operations and allocation/descriptor cleanup."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import errno
import json
import os
import re
import subprocess
import tempfile


ROOT = TESTS.parent
FIXTURES = ROOT / "tests"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--clang", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="C compiler for test probes")
    args = parser.parse_args()
    compiler, clang, cc = args.compiler.resolve(), args.clang.resolve(), args.cc.resolve()
    # Printing either result can allocate a console NativeBuffer.
    allocation_error = r"MEO (string allocation|object allocation|native buffer allocation|exception storage) failed"
    data = json.loads((FIXTURES / "stdlib/filesystem/filesystem_read_cases.json").read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory(prefix="meo-posix-filesystem-") as directory:
        root = Path(directory)
        app = root / "app"
        app.mkdir()
        source, output, probe = app / "main.meo", root / "program.c", root / "probe"

        def run(command, expected=None, status=0, fault=None):
            env = os.environ.copy()
            env.pop("MEO_FS_FAULT", None)
            if fault:
                env["MEO_FS_FAULT"] = fault
            env["MEO_CLANG"] = str(clang)
            result = subprocess.run([str(value) for value in command], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=30)
            if result.returncode != status or (expected is not None and
                                               result.stdout.rstrip("\r\n") != expected):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{result.stdout}{result.stderr}")
            return result

        def build(program):
            source.write_text(program, encoding="utf-8")
            run([compiler, "--emit-c", source, output])
            run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-I", root, "-o", probe,
                 FIXTURES / "platform/linux/providers/linux_filesystem_probe.c", "-lm"])

        build((FIXTURES / "stdlib/filesystem/runtime/filesystem_binary.meo").read_text(encoding="utf-8"))
        run([probe], "255\nlength\npath\n2\n255")
        for name, contents in (
            ("data.txt", b"abcde"), ("café.txt", b"z"), ("empty.txt", b""),
            ("utf8.txt", b"caf\xc3\xa9!"), ("utf8-edge.txt", b"x" * 4095 + b"\xf0\x9f\x98\x80"),
            ("nul.txt", b"a\x00b"), ("bad.txt", b"\xc0\xaf"), ("truncated.txt", b"\xf0\x9f\x98"),
            ("large.txt", b"x" * 9000),
        ):
            (root / name).write_bytes(contents)
        for name, contents in (
            ("filesystem", "module filesystem; public int64 value() { return 42; }"),
            ("builtin", "module builtin; public int64 value() { return 1; }"),
        ):
            (root / name).mkdir()
            (root / name / "main.meo").write_text(contents, encoding="utf-8")

        build((FIXTURES / "stdlib/filesystem/runtime/filesystem_callables.meo").read_text(encoding="utf-8"))
        run([probe], "hello\nhello\n2\nsaved\nopen")
        run([compiler, source])
        run([source.with_suffix("")], "hello\nhello\n2\nsaved\nopen")
        build("""\
module app; import std.console { print }; import std.filesystem { readText, FileError };
alias Read = string Function(string);
void main() {
    Read readValue = readText;
    try { string textValue2 = readValue("large.txt") ?? ""; print(textValue2.byteLength()); }
    catch (FileError errorValue) {
        print(errorValue.operationValue); print(errorValue.codeValue);
        print(errorValue.closeFailed); print(errorValue.closeCode);
    }
}
""")
        run([probe], "9000")
        run([probe], "read\n5\ntrue\n5", fault="read-close")
        sweep_env = os.environ.copy()
        sweep_env.pop("MEO_FS_FAULT", None)
        for failure in range(1, 128):
            result = subprocess.run([str(probe), str(failure)], cwd=root, env=sweep_env,
                                    capture_output=True, text=True, timeout=30)
            if result.returncode == 0 and result.stdout.rstrip("\r\n") == "9000":
                if failure == 1:
                    raise RuntimeError("Callable allocation sweep exercised no failures")
                break
            if result.returncode != 1 or not re.search(allocation_error, result.stderr):
                raise RuntimeError(f"Callable allocation failure {failure} leaked or failed unexpectedly:\n"
                                   f"{result.stdout}{result.stderr}")
        else:
            raise RuntimeError("Callable allocation sweep exceeded its limit")

        build(data["program"])
        run([probe], data["expected"])
        build(data["textProgram"])
        run([probe], data["expectedText"])
        run([probe], data["expectedText"], fault="short-read")
        run([probe], data["expectedText"], fault="interrupted")
        direct = root / "direct"
        run([cc, "-std=c99", "-DMEO_FS_DIRECT_PROBE", "-I", root, "-o", direct,
             FIXTURES / "platform/linux/providers/linux_filesystem_probe.c", "-lm"])
        run([direct], "")

        build("""\
module app; import std.console { print }; import std.filesystem as fs;
void main() {
    fs.createFile("binary.dat");
    own NativeBuffer bytesOwner = new NativeBuffer(3);
    weak NativeBuffer bytesView = bytesOwner;
    bytesOwner[0] = 0; bytesOwner[1] = 255; bytesOwner[2] = 65;
    print(fs.writeAt("binary.dat", bytesView, 3, 0));
    print(fs.size("binary.dat"));
    fs.truncateFile("binary.dat", 2);
    print(fs.readAt("binary.dat", bytesView, 0));
    print(bytesOwner[1]);
    fs.writeText("café.txt", "café!");
    print(fs.readText("café.txt"));
    print(fs.exists("missing"));
    print(fs.kind(".") == fs.PathKind.Directory);
    try { fs.createFile("binary.dat"); } catch (fs.FileError existsValue) { print(existsValue.operationValue); }
    try { fs.writeAt("binary.dat", bytesView, 4, 0); } catch (fs.FileError lengthValue) { print(lengthValue.operationValue); }
    try { fs.writeAt("binary.dat", bytesView, 1, 9223372036854775807); } catch (fs.FileError rangeValue) { print(rangeValue.operationValue); }
    try { fs.truncateFile("binary.dat", -1); } catch (fs.FileError negativeValue) { print(negativeValue.operationValue); }
    try { fs.writeText(".", "x"); } catch (fs.FileError directoryValue) { print(directoryValue.operationValue); }
}
""")
        run([probe], "3\n3\n2\n255\ncafé!\nfalse\ntrue\nopen\nlength\nrange\nlength\ntype")
        if (root / "binary.dat").read_bytes() != b"\x00\xff":
            raise RuntimeError("Binary write or truncation produced incorrect bytes")

        build("""\
module app; import std.console { print }; import std.filesystem as fs;
void main() {
    try { print(fs.readText("large.txt").byteLength()); }
    catch (fs.FileError errorValue) {
        print(errorValue.operationValue); print(errorValue.codeValue);
        print(errorValue.closeFailed); print(errorValue.closeCode);
    }
}
""")
        run([probe], "9000")
        run([probe], "read\n5\ntrue\n5", fault="read-close")
        run([probe], "close\n5\ntrue\n5", fault="close")
        run([probe], "open\n13\nfalse\n0", fault="open")
        for failure in range(1, 128):
            result = subprocess.run([str(probe), str(failure)], cwd=root, env=sweep_env,
                                    capture_output=True, text=True, timeout=30)
            if result.returncode == 0 and result.stdout.rstrip("\r\n") == "9000":
                if failure == 1:
                    raise RuntimeError("Filesystem allocation sweep exercised no failures")
                break
            if result.returncode != 1 or not re.search(allocation_error, result.stderr):
                raise RuntimeError(f"Allocation failure {failure} leaked or failed unexpectedly:\n"
                                   f"{result.stdout}{result.stderr}")
        else:
            raise RuntimeError("Filesystem allocation sweep exceeded its limit")
        failure_count = failure - 1

        build("""\
module app; import std.console { print }; import std.filesystem as fs;
void main() {
    try { fs.writeText("written.txt", "abc"); print("ok"); }
    catch (fs.FileError errorValue) {
        print(errorValue.operationValue); print(errorValue.codeValue);
        print(errorValue.closeFailed); print(errorValue.closeCode);
    }
}
""")
        for fault in ("short-write", "interrupted-write"):
            run([probe], "ok", fault=fault)
            if (root / "written.txt").read_bytes() != b"abc":
                raise RuntimeError(f"Text write did not recover from {fault}")
        for fault, expected in (
            ("write-close", "write\n5\ntrue\n5"),
            ("type-close", "type\n5\ntrue\n5"),
            ("zero-write", "write\n5\nfalse\n0"),
            ("truncate", "write\n13\nfalse\n0"),
        ):
            run([probe], expected, fault=fault)
        run([compiler, source])
        run([source.with_suffix("")], "ok")

        os.mkfifo(root / "fifo")
        (root / "dangling").symlink_to(root / "does-not-exist")
        build("""\
module app; import std.console { print }; import std.filesystem as fs;
void main() {
    own NativeBuffer bytesOwner = new NativeBuffer(1);
    weak NativeBuffer bytesView = bytesOwner;
    try { fs.readAt("fifo", bytesView, 0); }
    catch (fs.FileError readValue) { print(readValue.operationValue); }
    try { fs.writeText("fifo", "x"); }
    catch (fs.FileError write) { print(write.operationValue); }
    print(fs.kind("fifo") == fs.PathKind.Other);
    print(fs.exists("dangling"));
}
""")
        run([probe], "type\nopen\ntrue\nfalse")

        directories = json.loads((FIXTURES / "stdlib/filesystem/filesystem_directory_cases.json").read_text(encoding="utf-8"))
        contents = root / "contents"
        contents.mkdir()
        (root / "empty").mkdir()
        (root / "existing.bin").write_bytes(b"abc")
        (contents / "alpha.txt").write_text("a", encoding="utf-8")
        (contents / "beta.txt").write_text("b", encoding="utf-8")
        build(directories["program"])
        expected = "ok\n2\nfalse\ntrue\ntrue"
        run([probe], expected)
        for fault, result in (
            ("list-open", "list\n13\nfalse\n0"),
            ("list-next", "list\n5\nfalse\n0"),
            ("list-next-close", "list\n5\ntrue\n5"),
            ("list-close", "close\n5\ntrue\n5"),
        ):
            run([probe], result + "\n1\ntrue\nfalse\nfalse", fault=fault)
        for failure in range(1, 128):
            result = subprocess.run([str(probe), str(failure)], cwd=root, env=sweep_env,
                                    capture_output=True, text=True, timeout=30)
            if result.returncode == 0 and result.stdout.rstrip("\r\n") == expected:
                if failure == 1:
                    raise RuntimeError("Directory allocation sweep exercised no failures")
                break
            if result.returncode != 1 or not re.search(r"MEO .*(allocation|storage).*failed", result.stderr):
                raise RuntimeError(f"Directory allocation failure {failure} leaked:\n{result.stdout}{result.stderr}")
        else:
            raise RuntimeError("Directory allocation sweep exceeded its limit")
        directory_failures = failure - 1
        fault_env = dict(sweep_env, MEO_FS_FAULT="list-next-close")
        saw_close_error = False
        for failure in range(1, 128):
            result = subprocess.run([str(probe), str(failure)], cwd=root, env=fault_env,
                                    capture_output=True, text=True, timeout=30)
            if result.returncode == 0 and result.stdout.rstrip("\r\n") == "list\n5\ntrue\n5\n1\ntrue\nfalse\nfalse":
                break
            if result.returncode != 1 or not re.search(r"MEO .*(allocation|storage).*failed", result.stderr):
                raise RuntimeError(f"Directory failure cleanup {failure} failed:\n{result.stdout}{result.stderr}")
            saw_close_error |= "MEO native resource release failed" in result.stderr
        else:
            raise RuntimeError("Directory error allocation sweep exceeded its limit")
        if not saw_close_error:
            raise RuntimeError("Fatal allocation failure did not report directory close failure")
        build(directories["limits"].replace("\\\\", "/"))
        run([probe], "limit\n1\ntrue\nlimit\ntrue\nlength\n0\nmkdir\nmkdir\nmkdir\ntrue")
        build(directories["argumentOrder"])
        run([probe], "1\n2\n3\n4\ntrue")
        build(directories["iteration"])
        result = run([probe], status=1)
        if "MEO cannot structurally modify a list during iteration" not in result.stderr:
            raise RuntimeError("Directory enumeration did not reject mutation during iteration")

        invalid_dir = root / "invalid-names"
        invalid_dir.mkdir()
        name_fault = None
        try:
            fd = os.open(os.fsencode(invalid_dir) + b"/\xff", os.O_CREAT | os.O_WRONLY, 0o600)
        except OSError as error:
            if error.errno != errno.EILSEQ:
                raise
            # APFS rejects malformed names before enumeration.
            name_fault = "invalid-name"
        else:
            os.close(fd)
        build("""\
module app; import std.console { print }; import std.filesystem as fs;
void main() {
    own List<string> namesOwner = new List<string>(); weak List<string> namesView = &namesOwner; namesOwner.add("old");
    try { fs.listDirectory("invalid-names", namesView, 10, 100); }
    catch (fs.FileError errorValue) { print(errorValue.operationValue); }
    print(namesOwner.count()); print(namesOwner.contains("old"));
}
""")
        run([probe], "encoding\n1\ntrue", fault=name_fault)

        build("""\
module app; import std.console { print }; import std.filesystem as fs;
void main() {
    fs.createDirectory("moves");
    fs.writeText("moves/source", "source");
    fs.writeText("moves/existing", "keep");
    try { fs.rename("moves/source", "moves/existing"); }
    catch (fs.FileError existsValue) { print(existsValue.operationValue); }
    print(fs.readText("moves/source")); print(fs.readText("moves/existing"));
    try { fs.removeDirectory("moves"); }
    catch (fs.FileError nonempty) { print(nonempty.operationValue); }
    fs.rename("moves/source", "moves/moved");
    fs.removeFile("moves/moved"); fs.removeFile("moves/existing");
    fs.rename("moves", "moved-directory");
    print(fs.kind("moved-directory") == fs.PathKind.Directory);
    fs.removeDirectory("moved-directory");
    try { fs.removeFile("missing"); }
    catch (fs.FileError missingValue) { print(missingValue.operationValue); }
}
""")
        run([probe], "rename\nsource\nkeep\nrmdir\ntrue\nremove")
        run([compiler, source])
        run([source.with_suffix("")], "rename\nsource\nkeep\nrmdir\ntrue\nremove")

        contenders = []
        for label in ("a", "b"):
            (root / f"race-{label}").write_text(label, encoding="utf-8")
            race_source = root / f"race-project-{label}" / "app" / "main.meo"
            race_source.parent.mkdir(parents=True)
            race_source.write_text(
                'module app; import std.console { print }; import std.filesystem as fs; void main() { '
                f'try {{ fs.rename("race-{label}", "race-result"); print("won"); }} '
                'catch (fs.FileError errorValue) { print("lost"); } }', encoding="utf-8")
            run([compiler, race_source])
            contenders.append((label, race_source.with_suffix("")))
        processes = []
        gate_read, gate_write = os.pipe()
        try:
            for label, binary in contenders:
                processes.append((label, subprocess.Popen(
                    ["/bin/sh", "-c", 'IFS= read -r line; exec "$1"', "meo-race", str(binary)],
                    cwd=root, stdin=gate_read, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)))
            os.close(gate_read)
            gate_read = None
            os.write(gate_write, b"\n\n")
            os.close(gate_write)
            gate_write = None
            results = {}
            for label, process in processes:
                stdout, stderr = process.communicate(timeout=30)
                if process.returncode:
                    raise RuntimeError(f"Concurrent rename {label} failed: {stderr}")
                results[label] = stdout.strip()
        finally:
            if gate_read is not None:
                os.close(gate_read)
            if gate_write is not None:
                os.close(gate_write)
            for _, process in processes:
                if process.poll() is None:
                    process.kill()
                    process.wait()
        winners = [label for label, outcome in results.items() if outcome == "won"]
        losers = [label for label, outcome in results.items() if outcome == "lost"]
        if (len(winners) != 1 or len(losers) != 1 or
                (root / "race-result").read_text(encoding="utf-8") != winners[0] or
                (root / f"race-{losers[0]}").read_text(encoding="utf-8") != losers[0]):
            raise RuntimeError(f"Concurrent no-replace renames produced incorrect results: {results}")

        build("""\
module app; import std.console { print }; import std.filesystem as fs;
void main() {
    fs.writeText("atomic-source", "keep");
    try { fs.rename("atomic-source", "atomic-destination"); }
    catch (fs.FileError errorValue) { print(errorValue.operationValue); }
    print(fs.exists("atomic-source")); print(fs.exists("atomic-destination"));
}
""")
        run([probe], "rename\ntrue\nfalse", fault="rename-unsupported")

        saves = json.loads((FIXTURES / "stdlib/filesystem/filesystem_save_cases.json").read_text(encoding="utf-8"))
        (root / "nested").mkdir()
        (root / "nul-source.txt").write_bytes(b"a\x00b")
        (root / "bom-source.txt").write_bytes(b"\xef\xbb\xbfa")
        (root / "large-source.txt").write_bytes(b"x" * 9000)

        def no_save_temps():
            temporary = [path for folder in (root, root / "nested") for path in folder.glob(".meosave-*")]
            if temporary:
                raise RuntimeError(f"Staged save left temporary files: {temporary}")

        build(saves["program"].replace("\\\\", "/"))
        measured = run([probe, "count"], saves["expected"])
        attempts = re.search(r"^allocation attempts ([1-9][0-9]*)$", measured.stderr, re.MULTILINE)
        if not attempts:
            raise RuntimeError("Missing save allocation count")
        save_failures = int(attempts[1])
        no_save_temps()
        if ((root / "nul-copy.txt").read_bytes() != b"a\x00b" or
                (root / "bom-copy.txt").read_bytes() != b"\xef\xbb\xbfa" or
                (root / "wrong.txt").exists()):
            raise RuntimeError("Staged save did not preserve its input bytes or captured path")
        for failure in range(1, save_failures + 1):
            result = subprocess.run([str(probe), str(failure)], cwd=root, env=sweep_env,
                                    capture_output=True, text=True, timeout=30)
            no_save_temps()
            if result.returncode != 1 or not re.search(allocation_error, result.stderr):
                raise RuntimeError(f"Save allocation failure {failure} leaked:\n{result.stdout}{result.stderr}")
        name_limit = os.pathconf(root, "PC_NAME_MAX")
        long_name = "n" * min(250, name_limit if name_limit > 0 else 250)
        build(f'module app; import std.filesystem as fs; void main() {{ fs.saveText("{long_name}", "ok"); }}')
        run([probe], "")
        no_save_temps()
        if (root / long_name).read_text(encoding="utf-8") != "ok":
            raise RuntimeError("Staged save failed for a long valid filename")

        build(saves["faultProgram"])
        target = root / "target.txt"
        target.write_text("old", encoding="utf-8")
        run([compiler, source])
        run([source.with_suffix("")], "ok")
        if target.read_text(encoding="utf-8") != "new":
            raise RuntimeError("Uninstrumented staged save failed")
        no_save_temps()
        for fault, expected, contents_after in (
            ("save-open", "open\n13\nfalse\n0", "old"),
            ("type-close", "type\n5\ntrue\n5", "old"),
            ("write-close", "write\n5\ntrue\n5", "old"),
            ("zero-write", "write\n5\nfalse\n0", "old"),
            ("short-write", "ok", "new"),
            ("save-rename", "rename\n5\nfalse\n0", "old"),
            ("save-rename-close", "rename\n5\ntrue\n5", "old"),
            ("close", "close\n5\ntrue\n5", "new"),
        ):
            target.write_text("old", encoding="utf-8")
            run([probe], expected, fault=fault)
            if target.read_text(encoding="utf-8") != contents_after:
                raise RuntimeError(f"Staged save {fault} changed the destination incorrectly")
            no_save_temps()
        target.write_text("old", encoding="utf-8")
        result = run([probe], "rename\n5\nfalse\n0", fault="save-rename-cleanup")
        leftovers = list(root.glob(".meosave-*"))
        if (target.read_text(encoding="utf-8") != "old" or len(leftovers) != 1 or
                "MEO save cleanup failed: 13; temporary file " not in result.stderr or
                str(leftovers[0].name) not in result.stderr):
            raise RuntimeError("Staged save cleanup failure was not reported correctly")
        leftovers[0].unlink()
        no_save_temps()
        fault_env = dict(sweep_env, MEO_FS_FAULT="save-rename")
        for failure in range(1, 128):
            target.write_text("old", encoding="utf-8")
            result = subprocess.run([str(probe), str(failure)], cwd=root, env=fault_env,
                                    capture_output=True, text=True, timeout=30)
            no_save_temps()
            if target.read_text(encoding="utf-8") != "old":
                raise RuntimeError("Staged save failure changed the destination")
            if result.returncode == 0 and result.stdout.rstrip("\r\n") == "rename\n5\nfalse\n0":
                break
            if result.returncode != 1 or not re.search(allocation_error, result.stderr):
                raise RuntimeError(f"Save error allocation failure {failure} leaked:\n{result.stdout}{result.stderr}")
        else:
            raise RuntimeError("Save error allocation sweep exceeded its limit")
        print(f"PASS POSIX filesystem directories and saves: {directory_failures} directory and "
              f"{save_failures} save allocation failures")
        print(f"PASS POSIX filesystem reads, writes, metadata, errors, and {failure_count} allocation failures")


if __name__ == "__main__":
    main()
