#!/usr/bin/env python3
"""Reproduce why Mach-O LLD -t is NOT an input-open security boundary.

This is a negative regression audit, not a linker wrapper or TAPI validator.
A passing audit confirms blockers, never certifies a link. No downloaded
source, existing checkout, or installed SDK is modified.
"""

import argparse
import io
import os
from pathlib import Path
import re
import resource
import selectors
import signal
import subprocess
import sys
import tarfile
import tempfile
import time
from unittest import mock


LIMIT = 1024 * 1024
FILE_LIMIT = 16 * LIMIT


def bounded_run(command, *, pass_fds=(), timeout=30, limit=LIMIT):
    """Test-only POSIX runner: bound both pipes, time, and child file sizes.

    Kill the entire owned process group on failure, including when a descendant
    holds a pipe open after the direct child exits. This is not a filesystem
    sandbox. preexec_fn is only appropriate in this single-threaded test.
    """
    def child_limits():
        resource.setrlimit(resource.RLIMIT_FSIZE, (FILE_LIMIT, FILE_LIMIT))

    process = subprocess.Popen(
        [str(x) for x in command], stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        pass_fds=pass_fds, start_new_session=True, preexec_fn=child_limits,
        env={k: v for k, v in os.environ.items()
             if not k.startswith(("LD_", "DYLD_")) and
             k not in ("LLD_REPRODUCE", "LLD_IN_TEST", "LLVM_OPTIONS")},
    )
    complete = False
    try:
        chunks = [bytearray(), bytearray()]
        deadline = time.monotonic() + timeout
        with selectors.DefaultSelector() as selector:
            for index, pipe in enumerate((process.stdout, process.stderr)):
                os.set_blocking(pipe.fileno(), False)
                selector.register(pipe, selectors.EVENT_READ, index)
            while selector.get_map():
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise TimeoutError("child or inherited output pipe timed out")
                for key, _ in selector.select(min(remaining, 0.1)):
                    chunk = os.read(key.fd, 65536)
                    if not chunk:
                        selector.unregister(key.fileobj)
                    else:
                        output = chunks[key.data]
                        if len(chunk) > limit - len(output):
                            raise ValueError("child output exceeds capture limit")
                        output.extend(chunk)
            status = process.wait(timeout=max(0.001, deadline - time.monotonic()))
        result = subprocess.CompletedProcess(command, status, bytes(chunks[0]), bytes(chunks[1]))
        complete = True
        return result
    finally:
        if not complete:
            try:
                os.killpg(process.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
        process.stdout.close()
        process.stderr.close()
        process.wait()


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def success(result):
    require(result.returncode == 0 and not result.stderr,
            f"unexpected status {result.returncode}: {result.stderr!r}")


def read_bounded(path, limit=FILE_LIMIT):
    with path.open("rb") as stream:
        data = stream.read(limit + 1)
    require(len(data) <= limit, f"oversized artifact: {path}")
    return data


def check_fixture_map(data, image, obj, system):
    """Recognize the expected tiny fixture map, not arbitrary map semantics."""
    require(data and data.endswith(b"\n"), "empty or incomplete linker map")
    lines = data.splitlines()
    require(lines[:3] == [b"# Path: " + os.fsencode(image), b"# Arch: arm64",
                          b"# Object files:"], "unexpected linker map header")
    try:
        sections = lines.index(b"# Sections:", 3)
        symbols = lines.index(b"# Symbols:", sections + 1)
    except ValueError:
        raise AssertionError("missing linker map section or symbol table")
    require(lines[sections + 1:symbols][:1] ==
            [b"# Address\tSize    \tSegment\tSection"] and
            lines[symbols + 1:symbols + 2] ==
            [b"# Address\tSize    \tFile  Name"], "unexpected linker map columns")
    objects = {}
    for line in lines[3:sections]:
        match = re.fullmatch(rb"\[\s*(\d+)\] (.+)", line)
        require(match is not None, "malformed linker map object")
        index = int(match[1])
        require(index not in objects, "duplicate linker map object index")
        objects[index] = match[2]
    require(list(objects.values()).count(os.fsencode(obj)) == 1 and
            list(objects.values()).count(os.fsencode(system)) == 1,
            "fixture inputs missing or duplicated in linker map")
    object_index = next(index for index, name in objects.items()
                        if name == os.fsencode(obj))
    section_records = lines[sections + 2:symbols]
    require(section_records, "empty linker map sections")
    text_found = unwind_section_found = False
    for line in section_records:
        match = re.fullmatch(rb"0x([0-9A-Fa-f]+)\s+0x([0-9A-Fa-f]+)\s+(\S+)\s+(\S+)", line)
        require(match is not None, "malformed linker map section")
        if match[3] == b"__TEXT" and match[4] == b"__text" and int(match[2], 16) > 0:
            text_found = True
        if match[3] == b"__TEXT" and match[4] == b"__unwind_info" and int(match[2], 16) > 0:
            unwind_section_found = True
    require(text_found, "fixture text section missing")
    require(unwind_section_found, "fixture unwind section missing")
    symbol_records = lines[symbols + 2:]
    require(symbol_records, "empty linker map symbols")
    main_found = unwind_found = False
    for line in symbol_records:
        match = re.fullmatch(rb"0x([0-9A-Fa-f]+)\s+0x([0-9A-Fa-f]+)\s+"
                             rb"\[\s*(\d+)\] (.+)", line)
        require(match is not None and int(match[3]) in objects,
                "malformed linker map symbol")
        if int(match[3]) == object_index and match[4] == b"_main" and int(match[2], 16) > 0:
            main_found = True
        if (main_found and objects[int(match[3])] == b"linker synthesized" and
                match[4] == b"compact unwind info" and int(match[2], 16) > 0):
            unwind_found = True
    require(main_found, "fixture main symbol missing")
    require(unwind_found, "fixture compact unwind record missing after main")


def check_map_validator():
    image, obj, system = map(Path, ("/fixture/image", "/fixture/main.o", "/fixture/system.tbd"))
    sample = (b"# Path: /fixture/image\n# Arch: arm64\n# Object files:\n"
              b"[  0] linker synthesized\n[  1] /fixture/main.o\n[  2] /fixture/system.tbd\n"
              b"# Sections:\n# Address\tSize    \tSegment\tSection\n"
              b"0x1000\t0x0010\t__TEXT\t__text\n"
              b"0x1010\t0x0020\t__TEXT\t__unwind_info\n"
              b"# Symbols:\n# Address\tSize    \tFile  Name\n"
              b"0x1000\t0x0010\t[  1] _main\n"
              b"0x1010\t0x0020\t[  0] compact unwind info\n")
    check_fixture_map(sample, image, obj, system)
    for invalid in (b"", sample[:sample.index(b"# Sections:")],
                    sample[:sample.index(b"# Symbols:")], sample[:-3],
                    sample[:sample.index(b"0x1010\t0x0020\t[  0]")],
                    sample.replace(b"/fixture/image", b"/wrong/image"),
                    sample.replace(b"arm64", b"x86_64"),
                    sample.replace(b"/fixture/system.tbd", b"/wrong/system.tbd"),
                    sample.replace(b"_main", b"_other"),
                    sample.replace(b"__unwind_info", b"__other"),
                    sample.replace(b"[  0] compact unwind info", b"[  1] compact unwind info")):
        try:
            check_fixture_map(invalid, image, obj, system)
        except AssertionError:
            pass
        else:
            raise AssertionError("invalid fixture linker map accepted")
    # No end marker: losing an otherwise valid trailing record remains invisible.
    check_fixture_map(sample + b"0x1030\t0x0001\t[  0] extra\n", image, obj, system)
    print("PASS fixture map checks: selected truncations and wrong records rejected;"
          " complete-record truncation remains undetectable")


def check_reproducer_alias(archive, repro, alias, expected):
    # LLD places absolute input paths below the archive stem, without the
    # leading slash. alias's parent is canonical; do not resolve the symlink.
    name = repro.stem + "/" + alias.relative_to(alias.anchor).as_posix()
    members = archive.getmembers()
    require(len(members) <= 128, "too many reproducer members")
    matches = [member for member in members if member.name == name]
    require(len(matches) == 1 and matches[0].isfile() and
            matches[0].size == len(expected), "external alias not captured at expected path")
    with archive.extractfile(matches[0]) as captured:
        require(captured.read(len(expected) + 1) == expected,
                "external alias contents not captured")


def check_reproducer_validator():
    repro = Path("/fixture/repro.tar")
    alias = Path("/private/tmp/fixture/external-alias.tbd")
    name = "repro/private/tmp/fixture/external-alias.tbd"
    payload = b"fixture stub"

    def check(entries):
        data = io.BytesIO()
        with tarfile.open(fileobj=data, mode="w") as archive:
            for entry, content in entries:
                member = tarfile.TarInfo(entry)
                member.size = len(content)
                archive.addfile(member, io.BytesIO(content))
        data.seek(0)
        with tarfile.open(fileobj=data, mode="r:") as archive:
            check_reproducer_alias(archive, repro, alias, payload)

    check([(name, payload)])
    for entries in ([(name.replace("/fixture/", "/wrong/"), payload)],
                    [(name, b"wrong bytes!")], [(name, payload), (name, payload)]):
        try:
            check(entries)
        except AssertionError:
            pass
        else:
            raise AssertionError("invalid reproducer alias accepted")
    print("PASS reproducer checks: wrong same-suffix path, wrong bytes, duplicate rejected")


def check_runner():
    python = sys.executable
    for fd in (1, 2):
        try:
            bounded_run([python, "-c", f"import os; os.write({fd}, b'x'*4096)"], limit=32)
        except ValueError:
            pass
        else:
            raise AssertionError("output limit not enforced")
    try:
        bounded_run([python, "-c", "import time; time.sleep(20)"], timeout=0.1)
    except TimeoutError:
        pass
    else:
        raise AssertionError("timeout not enforced")
    try:
        bounded_run([python, "-c",
                     "import os,time; pid=os.fork(); "
                     "time.sleep(20) if pid == 0 else os._exit(0)"], timeout=0.1)
    except TimeoutError:
        pass
    else:
        raise AssertionError("inherited pipe timeout not enforced")
    result = bounded_run([python, "-c",
                          "import sys; sys.stderr.write('diagnostic'); sys.exit(7)"])
    require(result.returncode == 7 and result.stderr == b"diagnostic",
            "failure/diagnostic was lost")
    try:
        bounded_run(["/nonexistent/meo-trace-audit-executable"])
    except FileNotFoundError:
        pass
    else:
        raise AssertionError("exec failure was lost")
    # Fail allocation only in the runner, after a real child has started.
    # Popen's internal allocations remain untouched.
    started = []
    popen = subprocess.Popen

    def remember(*args, **kwargs):
        process = popen(*args, **kwargs)
        started.append(process)
        return process

    with mock.patch.object(subprocess, "Popen", side_effect=remember):
        with mock.patch.object(sys.modules[__name__], "bytearray",
                               side_effect=MemoryError, create=True):
            try:
                bounded_run([python, "-c", "import time; time.sleep(20)"])
            except MemoryError:
                pass
            else:
                raise AssertionError("allocation failure was lost")
    require(len(started) == 1 and started[0].poll() is not None and
            started[0].stdout.closed and started[0].stderr.closed,
            "allocation failure leaked a child or capture pipe")
    with tempfile.TemporaryDirectory(prefix="meo-trace-limit-", dir="/tmp") as directory:
        artifact = Path(directory) / "oversized"
        result = bounded_run([python, "-c",
                              "import os,sys; f=os.open(sys.argv[1], os.O_WRONLY|os.O_CREAT, 384); "
                              f"data=b'x'*65536; [os.write(f,data) for _ in range({FILE_LIMIT // 65536 + 2})]",
                              artifact])
        require(result.returncode != 0 and artifact.stat().st_size <= FILE_LIMIT,
                "child artifact limit not enforced")
    print("PASS bounded capture: stdout/stderr overflow, child/descendant timeout,"
          " exit/diagnostic, exec/allocation failure, artifact limit")


def stub(install_name, target="arm64-macos"):
    # install_name is YAML source, intentionally allowing escaped newlines in
    # the hostile-name test. This generates test fixtures, not trusted inputs.
    return (f"--- !tapi-tbd\n"
            f"tbd-version: 4\n"
            f"targets: [ {target} ]\n"
            f"install-name: {install_name}\n"
            f"exports:\n"
            f"  - targets: [ {target} ]\n"
            f"    symbols: [ _meo_trace_audit_unused ]\n"
            f"...\n").encode()


def audit(lld, cc, sdk):
    check_runner()
    check_map_validator()
    check_reproducer_validator()
    version = bounded_run([lld, "--version"])
    success(version)
    print(version.stdout.decode().strip())
    sdk_data = read_bounded(sdk / "usr/lib/libSystem.tbd", 4 * LIMIT)
    # This recognizes the installed test fixture, NOT general YAML or TAPI.
    # Never use this regex to validate untrusted TAPI or establish closure.
    names = re.findall(rb"^install-name: + '([^'\n]+)' *$", sdk_data, re.MULTILINE)
    require(len(names) > 1 and len(names) == len(set(names)) and
            names[0] == b"/usr/lib/libSystem.B.dylib" and
            sdk_data.count(b"--- !tapi-tbd\n") == len(names),
            "unsupported SDK test fixture syntax")
    require(b"/usr/lib/system/libcache.dylib" in names,
            "SDK test fixture has no embedded libcache")

    with tempfile.TemporaryDirectory(prefix="meo-lld-trace-audit-", dir="/tmp") as directory:
        # Canonicalization matters: /tmp -> /private/tmp otherwise delays LLD's
        # realpath-cache insertion until after recursive reexport processing.
        root = Path(directory).resolve()
        empty = root / "empty"
        empty.mkdir(mode=0o700)
        root_fd = os.open(empty, os.O_RDONLY | os.O_DIRECTORY)
        try:
            identity = os.fstat(root_fd)
            source, obj = root / "main.c", root / "main.o"
            source.write_text("int main(void) { return 0; }\n", encoding="ascii")
            success(bounded_run([cc, "-target", "arm64-apple-macos11",
                                 "-c", source, "-o", obj]))
            system = root / "system.tbd"
            system.write_bytes(sdk_data)
            image, link_map, repro = root / "image", root / "image.map", root / "repro.tar"
            command = [lld, "-arch", "arm64", "-platform_version", "macos", "11.0", "26.0",
                       "-Z", "-syslibroot", empty, "-t", obj, system, "-o", image,
                       "-map", link_map]

            require(not link_map.exists(), "baseline map already exists")
            baseline = bounded_run(command)
            success(baseline)
            expected = [os.fsencode(obj)] + [
                os.fsencode(system) + b"(" + name + b")" for name in names]
            require(baseline.stdout.splitlines() == expected,
                    "SDK baseline trace differs from fixture documents/order")
            baseline_map = read_bounded(link_map)
            check_fixture_map(baseline_map, image, obj, system)
            success(bounded_run([image]))
            print(f"PASS SDK: {len(names)} embedded documents, executable ran")

            # With descriptor inputs, toString() does not append installName:
            # all embedded documents become indistinguishable trace records.
            with system.open("rb") as stream:
                fd = stream.fileno()
                descriptor = f"/dev/fd/{fd}"
                arguments = [descriptor if x == system else x for x in command]
                result = bounded_run(arguments, pass_fds=(fd,))
            success(result)
            require(result.stdout.splitlines() ==
                    [os.fsencode(obj)] + [descriptor.encode()] * len(names),
                    "descriptor trace behavior changed; re-audit LLD")
            print(f"BLOCKER descriptor trace: {len(names)} identical document records")

            # Add (not replace) a reexport via a symlink to the same stub.
            # Its path is captured in the reproducer, but not trace or map;
            # the source explanation attributes this to the realpath cache.
            alias = root / "external-alias.tbd"
            alias.symlink_to(system)
            marker = b"libraries:       [ "
            require(sdk_data.count(marker) >= 1, "unsupported reexport fixture syntax")
            modified = sdk_data.replace(marker, marker + b"'" + os.fsencode(alias) + b"', ", 1)
            system.write_bytes(modified)
            link_map.unlink()  # The descriptor link also wrote this path.
            result = bounded_run(command + ["--reproduce=" + str(repro)])
            success(result)
            comparison_map = read_bounded(link_map)
            check_fixture_map(comparison_map, image, obj, system)
            require(result.stdout == baseline.stdout and comparison_map == baseline_map,
                    "cached alias trace/map counterexample changed; re-audit LLD")
            require(repro.stat().st_size <= FILE_LIMIT, "oversized reproducer")
            with tarfile.open(repro, "r:") as archive:
                check_reproducer_alias(archive, repro, alias, modified)
            success(bounded_run([image]))
            print("BLOCKER external alias: status=0, stderr=empty, trace/map IDENTICAL;"
                  " reproducer contains alias path and exact bytes; executable ran")

            # relativeToRoot removes ".." lexically, before TarWriter's
            # duplicate suppression. The kernel resolves a symlink first.
            # Thus two different files can have the same archived name.
            external = root / "outside"
            external.mkdir()
            (external / "child").mkdir()
            (root / "pivot").symlink_to(external / "child", target_is_directory=True)
            hidden_path = root / "pivot" / ".." / "system.tbd"
            hidden_data = stub("'/meo-audit-external.dylib'")
            (external / "system.tbd").write_bytes(hidden_data)
            modified = sdk_data.replace(
                marker, marker + b"'" + os.fsencode(hidden_path) + b"', ", 1)
            system.write_bytes(modified)
            repro.unlink()
            result = bounded_run(command + ["--reproduce=" + str(repro)])
            success(result)
            require(os.fsencode(hidden_path) + b"(/meo-audit-external.dylib)\n" in
                    result.stdout, "external normalized-path collision was not loaded")
            require(repro.stat().st_size <= FILE_LIMIT, "oversized reproducer")
            with tarfile.open(repro, "r:") as archive:
                members = archive.getmembers()
                require(len(members) <= 128, "too many reproducer members")
                name = repro.stem + "/" + system.relative_to(system.anchor).as_posix()
                matches = [member for member in members if member.name == name]
                require(len(matches) == 1 and matches[0].isfile(),
                        "normalized collision did not collapse to one tar entry")
                with archive.extractfile(matches[0]) as captured:
                    require(captured.read(len(modified) + 1) == modified,
                            "first input was not the captured collision entry")
                for member in members:
                    if member.isfile():
                        with archive.extractfile(member) as captured:
                            require(captured.read() != hidden_data,
                                    "external colliding bytes unexpectedly captured")
            print("BLOCKER reproducer: symlink/.. external input has allowed normalized"
                  " name and its different bytes are omitted")

            system.write_bytes(sdk_data)
            override = root / "libcache.tbd"
            override.write_bytes(stub("'/usr/lib/system/libcache.dylib'"))
            overridden = bounded_run(command + ["-L", root])
            success(overridden)
            require(os.fsencode(override) + b"(/usr/lib/system/libcache.dylib)\n" in
                    overridden.stdout and
                    os.fsencode(system) + b"(/usr/lib/system/libcache.dylib)\n" not in
                    overridden.stdout, "external stub did not override embedded document")
            override.write_bytes(stub("'/usr/lib/system/libcache.dylib'", "x86_64-macos"))
            rejected = bounded_run(command + ["-L", root])
            require(rejected.returncode != 0 and b"incompatible" in rejected.stderr,
                    "incompatible external override not rejected")
            override.unlink()
            system.write_bytes(sdk_data.replace(
                b"install-name:    '/usr/lib/system/libcache.dylib'",
                b"install-name:    '/usr/lib/system/meo-no-such-embedded-name.dylib'", 1))
            missing = bounded_run(command)
            require(missing.returncode != 0 and b"unable to locate re-export" in missing.stderr,
                    "missing embedded document did not fail with diagnostic")
            print("PASS external override wins; incompatible override and missing document fail")

            system.write_bytes(stub('"/usr/lib/unused.dylib)\\nFORGED_TRACE_RECORD\\n("'))
            hostile = bounded_run(command)
            success(hostile)
            require(b"FORGED_TRACE_RECORD" in hostile.stdout.splitlines(),
                    "hostile name trace behavior changed; re-audit LLD")
            print("BLOCKER hostile install-name: unescaped newline emits a forged trace line")

            # Only a fixture sanity check. Neither these checks nor mode 0700
            # prevent same-UID mutation between checks. No safety claim follows.
            final = os.stat(empty, follow_symlinks=False)
            require((identity.st_dev, identity.st_ino) == (final.st_dev, final.st_ino) and
                    not os.listdir(root_fd), "test syslibroot changed")
        finally:
            os.close(root_fd)
    print("PASS negative audit: trace-only input-open certification remains BLOCKED")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--lld", required=True, type=Path)
    parser.add_argument("--cc", type=Path, default=Path("/usr/bin/clang"))
    parser.add_argument("--sdk", type=Path)
    args = parser.parse_args()
    require(sys.platform == "darwin" and os.uname().machine == "arm64",
            "this SDK audit requires an Apple Silicon Mac")
    sdk = args.sdk
    if sdk is None:
        result = bounded_run(["/usr/bin/xcrun", "--show-sdk-path"])
        success(result)
        sdk = Path(os.fsdecode(result.stdout).strip())
    require(args.lld.is_file() and args.cc.is_file(), "missing linker or C compiler")
    # LLD selects its flavor using argv[0]; resolving the ld64.lld symlink
    # would invoke the generic lld driver instead.
    audit(args.lld.absolute(), args.cc.absolute(), sdk.resolve(strict=True))


if __name__ == "__main__":
    main()
