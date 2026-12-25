#!/usr/bin/env python3
"""Stage a relocatable Windows Clang/LLD/MinGW toolchain from an MSYS2 prefix."""

import argparse
import os
from pathlib import Path
import shutil
import struct
import sys


REQUIRED_TOOLS = ("clang.exe", "ld.lld.exe", "llvm-objdump.exe")
SKIP_INCLUDE_DIRS = {
    "c++", "clang", "clang-c", "lld", "llvm", "llvm-c",
}
SKIP_LIB_DIRS = {"cmake", "clang"}
SKIP_LIB_PREFIXES = ("python",)
SKIP_LIB_FILE_PREFIXES = (
    "libclang", "liblld", "libllvm", "liblto", "libremarks",
)
def system_dll_dirs():
    root = Path(os.environ.get("SystemRoot", r"C:\Windows"))
    return (root / "System32", root / "SysWOW64")


def tree_stats(path):
    files = 0
    size = 0
    for root, _, names in os.walk(path):
        for name in names:
            files += 1
            size += (Path(root) / name).stat().st_size
    return files, size


def rva_to_offset(rva, sections):
    for virtual_address, span, raw_pointer in sections:
        if virtual_address <= rva < virtual_address + span:
            return raw_pointer + (rva - virtual_address)
    raise RuntimeError(f"PE RVA {rva:#x} is outside the mapped sections")


def read_c_string(data, offset):
    end = data.find(b"\0", offset)
    if end < 0:
        raise RuntimeError("unterminated PE string")
    return data[offset:end].decode("ascii")


def pe_imported_dlls(path):
    data = path.read_bytes()
    if data[:2] != b"MZ":
        raise RuntimeError(f"not a PE file: {path}")
    pe_offset = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe_offset:pe_offset + 4] != b"PE\0\0":
        raise RuntimeError(f"missing PE signature: {path}")
    coff = pe_offset + 4
    _, section_count, _, _, _, optional_size, _ = struct.unpack_from("<HHIIIHH", data, coff)
    optional = coff + 20
    magic = struct.unpack_from("<H", data, optional)[0]
    if magic == 0x20B:
        directory_offset = optional + 112
    elif magic == 0x10B:
        directory_offset = optional + 96
    else:
        raise RuntimeError(f"unsupported PE optional header in {path}")
    directory_count = struct.unpack_from("<I", data, directory_offset - 4)[0]
    sections = []
    section_offset = optional + optional_size
    for index in range(section_count):
        entry = section_offset + index * 40
        virtual_size, virtual_address, raw_size, raw_pointer = struct.unpack_from(
            "<IIII", data, entry + 8)
        sections.append((virtual_address, max(virtual_size, raw_size), raw_pointer))

    names = []
    if directory_count > 1:
        import_rva, import_size = struct.unpack_from("<II", data, directory_offset + 8)
        if import_rva and import_size:
            offset = rva_to_offset(import_rva, sections)
            while True:
                lookup, _, _, name_rva, address = struct.unpack_from("<IIIII", data, offset)
                if lookup == 0 and name_rva == 0 and address == 0:
                    break
                names.append(read_c_string(data, rva_to_offset(name_rva, sections)))
                offset += 20
    if directory_count > 13:
        delay_rva, delay_size = struct.unpack_from("<II", data, directory_offset + 13 * 8)
        if delay_rva and delay_size:
            offset = rva_to_offset(delay_rva, sections)
            while True:
                attributes, name_rva = struct.unpack_from("<II", data, offset)
                if attributes == 0 and name_rva == 0:
                    break
                if attributes & 1:
                    names.append(read_c_string(data, rva_to_offset(name_rva, sections)))
                offset += 32
    return names


def is_system_dll(name):
    lower = name.lower()
    if lower.startswith(("api-ms-win-", "ext-ms-")):
        return True
    return any((directory / name).is_file() or (directory / lower).is_file()
               for directory in system_dll_dirs())


def find_bin_file(bin_dir, name):
    direct = bin_dir / name
    if direct.is_file():
        return direct
    lowered = name.lower()
    for candidate in bin_dir.iterdir():
        if candidate.is_file() and candidate.name.lower() == lowered:
            return candidate
    return None


def copy_runtime_closure(prefix, destination):
    bin_dir = prefix / "bin"
    destination.mkdir(parents=True, exist_ok=True)
    pending = []
    copied = set()
    for tool in REQUIRED_TOOLS:
        source = find_bin_file(bin_dir, tool)
        if source is None:
            raise RuntimeError(f"missing required tool {tool} in {bin_dir}")
        pending.append(source)
    while pending:
        source = pending.pop()
        key = source.name.lower()
        if key in copied:
            continue
        shutil.copy2(source, destination / source.name)
        copied.add(key)
        if source.suffix.lower() not in {".exe", ".dll"}:
            continue
        for dll_name in pe_imported_dlls(source):
            dependency = find_bin_file(bin_dir, dll_name)
            if dependency is not None:
                pending.append(dependency)
                continue
            if is_system_dll(dll_name):
                continue
            raise RuntimeError(
                f"{source.name} needs {dll_name}, which is not in {bin_dir}")
    return copied


def skip_include_dir(name):
    lower = name.lower()
    return lower in SKIP_INCLUDE_DIRS or lower.startswith("python")


def skip_lib_dir(name):
    lower = name.lower()
    return lower in SKIP_LIB_DIRS or lower.startswith(SKIP_LIB_PREFIXES)


def skip_lib_file(name):
    lower = name.lower()
    if lower.endswith(".exe"):
        return True
    return lower.startswith(SKIP_LIB_FILE_PREFIXES)


def copy_include_tree(source, destination):
    destination.mkdir(parents=True, exist_ok=True)
    for entry in source.iterdir():
        if entry.is_dir():
            if skip_include_dir(entry.name):
                continue
            shutil.copytree(entry, destination / entry.name, dirs_exist_ok=True)
        elif entry.is_file():
            shutil.copy2(entry, destination / entry.name)


def copy_lib_tree(source, destination):
    destination.mkdir(parents=True, exist_ok=True)
    for root, dirs, files in os.walk(source):
        dirs[:] = [name for name in dirs if not skip_lib_dir(name)]
        relative = Path(root).relative_to(source)
        target_root = destination / relative
        target_root.mkdir(parents=True, exist_ok=True)
        for name in files:
            if skip_lib_file(name):
                continue
            shutil.copy2(Path(root) / name, target_root / name)


def package_windows(prefix, output):
    prefix = prefix.resolve()
    output = output.resolve()
    resource_dir = prefix / "lib" / "clang"
    include_dir = prefix / "include"
    lib_dir = prefix / "lib"
    if not resource_dir.is_dir():
        raise RuntimeError(f"Clang resource directory is missing: {resource_dir}")
    if not include_dir.is_dir() or not lib_dir.is_dir():
        raise RuntimeError(f"MinGW sysroot is incomplete under {prefix}")

    llvm_bin = output / "llvm" / "bin"
    llvm_lib = output / "llvm" / "lib"
    mingw = output / "mingw"
    for path in (output / "llvm", mingw):
        if path.exists():
            shutil.rmtree(path)
    copied = copy_runtime_closure(prefix, llvm_bin)
    shutil.copytree(resource_dir, llvm_lib / "clang")
    copy_include_tree(include_dir, mingw / "include")
    copy_lib_tree(lib_dir, mingw / "lib")
    target_root = prefix / "x86_64-w64-mingw32"
    if (target_root / "include").is_dir():
        copy_include_tree(target_root / "include", mingw / "x86_64-w64-mingw32" / "include")
    if (target_root / "lib").is_dir():
        copy_lib_tree(target_root / "lib", mingw / "x86_64-w64-mingw32" / "lib")

    for tool in REQUIRED_TOOLS:
        if not (llvm_bin / tool).is_file():
            raise RuntimeError(f"staged toolchain is missing {tool}")
    if not (mingw / "include").is_dir() or not (mingw / "lib").is_dir():
        raise RuntimeError("staged MinGW sysroot is incomplete")

    llvm_files, llvm_bytes = tree_stats(output / "llvm")
    mingw_files, mingw_bytes = tree_stats(mingw)
    print(
        f"PASS staged Windows toolchain in {output}: "
        f"{len(copied)} runtime files, "
        f"llvm {llvm_bytes / (1024 * 1024):.1f} MB/{llvm_files} files, "
        f"mingw {mingw_bytes / (1024 * 1024):.1f} MB/{mingw_files} files"
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prefix", type=Path, required=True,
                        help="MSYS2 MinGW prefix, usually <msys2>/mingw64")
    parser.add_argument("--output", type=Path, required=True,
                        help="installation directory that will receive llvm/ and mingw/")
    args = parser.parse_args()
    try:
        package_windows(args.prefix, args.output)
    except RuntimeError as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
