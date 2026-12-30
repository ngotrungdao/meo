"""Helpers for compiler integration tests."""

import os
import re
from pathlib import Path
import shutil
import struct
import subprocess


def run_command(command, cwd, env=None):
    result = subprocess.run([str(argument) for argument in command], cwd=cwd,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding="utf-8", errors="replace", env=env)
    return result.returncode, result.stdout.rstrip("\r\n")


def allocation_sites(probe, root, env=None):
    # A recovered fault can produce normal output. Measure the entire
    # successful path before injecting failures instead of stopping early.
    status, result = run_command([probe, "count"], root, env)
    return measured_sites(status, result)


def measured_sites(status, result):
    match = re.search(r"^allocation attempts (\d+)$", result, re.MULTILINE)
    if status or not match or not int(match[1]):
        raise RuntimeError(f"missing allocation count: {status} {result}")
    return range(1, int(match[1]) + 1)


def sweep_native_owners(run, exe, expected, expected_events=None):
    """Count through the provider ledger so every run checks release balance."""
    status, text, events = run(exe, "count")
    sites = measured_sites(status, text)
    if text != f"{expected}\nallocation attempts {len(sites)}" or (
            expected_events is not None and events != expected_events):
        raise RuntimeError(f"unexpected native result: {events}\n{text}")
    for failure in sites:
        status, text, events = run(exe, failure)
        if not status and text == expected and (expected_events is None or events == expected_events):
            continue
        if status != 1 or not re.search(
                r"MEO (object allocation|string allocation|exception storage|out of memory|"
                r"native (?:buffer|string|array) allocation|embedded list allocation)", text):
            raise RuntimeError(f"native allocation {failure}: {status}\n{text}")


def sweep_file_allocations(probe, root, env, reset=None, verify=None):
    """Recreate the same initial files before counting and each fault."""
    if reset:
        reset()
    sites = allocation_sites(probe, root, env)
    if verify:
        verify()
    for mode in ("once", "repeat"):
        for failure in sites:
            if reset:
                reset()
            status, text = run_command([probe, failure, mode], root, env)
            # Borrowing a caller-owned FileInfo can fail before the metadata query.
            diagnostic = re.search(
                r"MEO (object allocation|native buffer allocation|string allocation|"
                r"embedded list allocation|exception storage|weak handle acquisition) failed", text)
            if status != 1 or not diagnostic or re.search(r"live allocation|handle leaked|Sanitizer|runtime error:", text):
                raise RuntimeError(f"Filesystem {mode} allocation failure {failure} was not cleaned up: {text}")
            if verify:
                verify()
    print(f"PASS {len(sites)} single and persistent filesystem allocation failures", flush=True)


def sweep_utf8_allocations(probe, root, label):
    sites = allocation_sites(probe, root)
    diagnostics = set()
    for site in sites:
        for mode in ("once", "repeat"):
            status, text = run_command([probe, site, mode], root)
            match = re.search(r"MEO ([a-z ]+ allocation|exception storage|weak handle acquisition) failed", text)
            if status != 1 or not match or re.search(r"live allocation|Sanitizer|runtime error:", text):
                raise RuntimeError(f"{label} fault {site} {mode}: {status} {text}")
            diagnostics.add(match[1])
    print(f"PASS {label}, {len(sites)} allocation sites twice")
    return diagnostics


def sweep_io_allocations(exe, data, expected, message, status=0, stderr=b"", *, arguments=(), env=None):
    """Count the successful path and fail each position once and continuously."""
    def run(index, mode):
        return subprocess.run([str(exe), str(index), mode, *arguments], cwd=exe.parent, env=env,
                              input=data, capture_output=True, timeout=30)

    # Keep argc stable. Some fixtures echo the probe index to stderr.
    baseline = run("count", "single")
    report = re.fullmatch(re.escape(stderr.replace(b"{index}", b"count")) +
                          rb"allocation attempts (\d+)\r?\n", baseline.stderr)
    if (baseline.returncode != status or baseline.stdout != expected or
            not report or not int(report[1])):
        raise RuntimeError(f"{message} invalid allocation baseline: {baseline!r}")
    count = int(report[1])
    for mode in ("single", "repeat"):
        for index in range(1, count + 1):
            result = run(index, mode)
            prefix = stderr.replace(b"{index}", str(index).encode())
            error = re.fullmatch(rb"(.*)MEO (?:string allocation|exception storage|object allocation|"
                                 rb"native buffer allocation) failed\r?\n", result.stderr)
            if (result.returncode != 1 or not expected.startswith(result.stdout) or
                    not error or not prefix.startswith(error[1])):
                raise RuntimeError(f"{message} {mode} failure {index}/{count}: {result!r}")
    print(f"PASS {message} ({count} single and {count} persistent failures)", flush=True)


def find_archiver(compiler):
    compiler = Path(compiler).resolve()
    bundled = compiler.with_name("llvm-ar.exe")
    if bundled.is_file():
        return bundled
    archiver = shutil.which("llvm-ar") or shutil.which("ar")
    if archiver:
        return Path(archiver)
    raise RuntimeError("LLVM ar or a system ar archiver is required for native test archives")


def install_windows_clang_probe_config(compiler, sysroot):
    compiler = Path(compiler).resolve()
    sysroot = Path(sysroot).resolve()
    linker = compiler.parent / "ld.lld.exe"
    if not compiler.is_file() or not linker.is_file() or not (sysroot / "include").is_dir():
        raise RuntimeError("Windows compiler bundle is missing Clang, LLD, or its MinGW sysroot")

    config = compiler.parent / "clang.cfg"
    previous = config.read_bytes() if config.is_file() else None
    try:
        config.write_text("\n".join((
            "--target=x86_64-w64-windows-gnu",
            f'--sysroot="{sysroot.as_posix()}"',
            f'--ld-path="{linker.as_posix()}"',
            "-rtlib=libgcc",
            "--unwindlib=libgcc",
            "-static",
            "-Wl,--dynamicbase",
        )) + "\n", encoding="utf-8")
    except OSError:
        if previous is None:
            config.unlink(missing_ok=True)
        else:
            config.write_bytes(previous)
        raise

    def restore():
        if previous is None:
            config.unlink(missing_ok=True)
        else:
            config.write_bytes(previous)

    return restore


def windows_clang_environment(clang):
    env = dict(os.environ)
    for name in ("CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "OBJC_INCLUDE_PATH",
                 "OBJCPLUS_INCLUDE_PATH", "LIBRARY_PATH", "COMPILER_PATH", "GCC_EXEC_PREFIX",
                 "CCC_OVERRIDE_OPTIONS", "CLANG_CONFIG_FILE", "SDKROOT", "LIB", "INCLUDE",
                 "LINK", "CL", "_CL_"):
        env.pop(name, None)
    windows = Path(os.environ["SystemRoot"])
    env["PATH"] = os.pathsep.join(map(str, (clang.parent, windows / "System32", windows)))
    return env


def _archive_member(name, content):
    header = (f"{name:<16}{'0':<12}{'0':<6}{'0':<6}{'100644':<8}"
              f"{len(content):<10}`\n").encode("ascii")
    if len(header) != 60:
        raise RuntimeError("Invalid COFF archive member header")
    return header + content + (b"\n" if len(content) & 1 else b"")


def _coff_defined_symbols(data):
    if len(data) < 20:
        raise RuntimeError("Truncated COFF object header")
    symbol_table = struct.unpack_from("<I", data, 8)[0]
    symbol_count = struct.unpack_from("<I", data, 12)[0]
    end = symbol_table + symbol_count * 18
    if symbol_table < 20 or end > len(data) or end + 4 > len(data):
        raise RuntimeError("Invalid COFF symbol table")
    string_size = struct.unpack_from("<I", data, end)[0]
    if string_size < 4 or end + string_size > len(data):
        raise RuntimeError("Invalid COFF string table")
    names = []
    index = 0
    while index < symbol_count:
        offset = symbol_table + index * 18
        entry = data[offset:offset + 18]
        section = struct.unpack_from("<h", entry, 12)[0]
        storage_class, auxiliary_count = entry[16], entry[17]
        if ((storage_class == 2 and section > 0) or
                (storage_class == 105 and section == 0 and auxiliary_count == 1)):
            if entry[:4] == b"\0\0\0\0":
                name_offset = struct.unpack_from("<I", entry, 4)[0]
                start = end + name_offset
                if name_offset < 4 or start >= end + string_size:
                    raise RuntimeError("Invalid COFF symbol name")
                finish = data.find(b"\0", start, end + string_size)
                if finish < 0:
                    raise RuntimeError("Unterminated COFF symbol name")
                name = data[start:finish]
            else:
                name = entry[:8].split(b"\0", 1)[0]
            if not name:
                raise RuntimeError("Empty COFF symbol name")
            names.append(name)
        index += 1 + auxiliary_count
    return names


def _indexed_coff_archive(objects):
    symbol_entries = []
    for member_index, data in enumerate(objects):
        symbol_entries.extend((name, member_index) for name in _coff_defined_symbols(data))
    return indexed_archive(objects, symbol_entries)


def indexed_archive(objects, symbol_entries):
    """Build a small indexed ar file without an ambient system archiver."""
    symbol_table_size = 4 + len(symbol_entries) * 4 + sum(len(name) + 1 for name, _ in symbol_entries)
    offsets = []
    cursor = 8 + len(_archive_member("/", bytes(symbol_table_size)))
    members = []
    for index, data in enumerate(objects):
        offsets.append(cursor)
        member = _archive_member(f"meo-{index}.obj/", data)
        members.append(member)
        cursor += len(member)
    table = (struct.pack(">I", len(symbol_entries)) +
             b"".join(struct.pack(">I", offsets[index]) for _, index in symbol_entries) +
             b"".join(name + b"\0" for name, _ in symbol_entries))
    return b"!<arch>\n" + _archive_member("/", table) + b"".join(members)


def build_windows_coff_archive(compiler, source, archive, cwd, include_dirs=(), extra_flags=()):
    compiler = Path(compiler).resolve()
    clang = compiler.parent / "llvm" / "bin" / "clang.exe"
    sysroot = compiler.parent / "mingw"
    if not clang.is_file() or not (sysroot / "include").is_dir():
        raise RuntimeError("Windows compiler bundle is missing Clang or its MinGW sysroot")
    archive = Path(archive)
    obj = archive.with_suffix(archive.suffix + ".obj")
    source = Path(source)
    source_text = source.read_text(encoding="utf-8")
    if "__declspec(dllexport)" in source_text:
        archive_source = archive.with_suffix(archive.suffix + ".c")
        archive_source.write_text(source_text.replace("__declspec(dllexport)", ""), encoding="utf-8")
        source = archive_source
    command = [clang, "--no-default-config", "--target=x86_64-w64-windows-gnu",
               f"--sysroot={sysroot}", *extra_flags, "-std=c99"]
    for include_dir in include_dirs:
        command.extend(["-I", include_dir])
    command.extend(["-c", "-o", obj, source])
    status, text = run_command(command, cwd, windows_clang_environment(clang))
    if status:
        raise RuntimeError(f"Could not compile COFF provider archive: {text}")
    archive.write_bytes(_indexed_coff_archive([obj.read_bytes()]))


def build_windows_executable(compiler, output, sources, cwd, include_dirs=(), extra_flags=()):
    compiler = Path(compiler).resolve()
    clang = compiler.parent / "llvm" / "bin" / "clang.exe"
    sysroot = compiler.parent / "mingw"
    linker = clang.parent / "ld.lld.exe"
    if not clang.is_file() or not linker.is_file() or not (sysroot / "include").is_dir():
        raise RuntimeError("Windows compiler bundle is missing Clang, LLD, or its MinGW sysroot")
    command = [clang, "--no-default-config", "--target=x86_64-w64-windows-gnu",
               f"--sysroot={sysroot}", f"--ld-path={linker}", "-rtlib=libgcc",
               "-static", "-Wl,--dynamicbase", "-std=c99", *extra_flags]
    for include_dir in include_dirs:
        command.extend(["-I", include_dir])
    command.extend(["-o", output, *sources])
    status, text = run_command(command, cwd, windows_clang_environment(clang))
    if status:
        raise RuntimeError(f"Could not link Windows Clang executable: {text}")
