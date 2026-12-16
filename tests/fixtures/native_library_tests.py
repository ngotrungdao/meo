#!/usr/bin/env python3
"""Verify native archive and DLL provider validation and linking."""

import argparse
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

from package_build_tests import exclusive_file, junction
from test_support import run_command, windows_clang_environment


FIXTURES = Path(__file__).resolve().parent


def test_coff_archives(compiler, tcc, root, driver, clang, sysroot):
    probe = root / "coff-archive-probe.exe"
    status, text = run_command(
        [tcc, "-std=c99", "-I", driver, "-o", probe,
         FIXTURES / "windows_coff_archive_probe.c", driver / "native" / "pe-x64" / "native_pe.c",
         driver / "native" / "archive" / "native_archive.c", driver / "common" / "native_symbols.c"], root)
    if status:
        raise RuntimeError(f"Could not build COFF archive probe: {text}")

    def object_file(*, machine=0x8664, code=True, function=True):
        data = bytearray(83)
        struct.pack_into("<HHIIIHH", data, 0, machine, 1, 0, 61, 1, 0, 0)
        data[20:25] = b".text"
        struct.pack_into("<II", data, 36, 1, 60)
        struct.pack_into("<I", data, 56, 0x60000020 if code else 0xC0000040)
        data[60] = 0xC3
        data[61:64] = b"foo"
        struct.pack_into("<IhHBB", data, 69, 0, 1, 0x20 if function else 0, 2, 0)
        struct.pack_into("<I", data, 79, 4)
        return bytes(data)

    def section_object(name, long_name=False):
        data = bytearray(object_file())
        data[60:60] = bytes(40)
        struct.pack_into("<H", data, 2, 2)
        struct.pack_into("<I", data, 8, 101)
        struct.pack_into("<I", data, 40, 100)
        data[60:68] = b"/4\0\0\0\0\0\0" if long_name else name.ljust(8, b"\0")
        if long_name:
            struct.pack_into("<I", data, 119, 4 + len(name) + 1)
            data.extend(name + b"\0")
        content = b" /DEFAULTLIB:unexpected.lib"
        struct.pack_into("<II", data, 76, len(content), len(data))
        struct.pack_into("<I", data, 96, 0x00100A00)
        data.extend(content)
        return bytes(data)

    def uninitialized_object():
        data = bytearray(section_object(b".bss"))
        struct.pack_into("<II", data, 76, 8, 0)
        struct.pack_into("<I", data, 96, 0xC0000080)
        return bytes(data)

    def uninitialized_function():
        data = bytearray(object_file())
        struct.pack_into("<I", data, 40, 0)
        struct.pack_into("<I", data, 56, 0x600000A0)
        return bytes(data)

    def weak_alias(target=2):
        data = bytearray(object_file())
        data[79:79] = bytes(36)
        struct.pack_into("<I", data, 12, 3)
        struct.pack_into("<IhHBB", data, 69, 0, 0, 0, 105, 1)
        struct.pack_into("<II", data, 79, target, 3)
        data[97:102] = b".weak"
        struct.pack_into("<IhHBB", data, 105, 0, 1, 0x20, 2, 0)
        return bytes(data)

    def member(name, content):
        header = (f"{name:<16}{'0':<12}{'0':<6}{'0':<6}{'0':<8}{len(content):<10}`\n").encode("ascii")
        return header + content + (b"\n" if len(content) & 1 else b"")

    def archive(obj, *, index_name=b"foo", index_offset=80):
        table = struct.pack(">II", 1, index_offset) + index_name + b"\0"
        return b"!<arch>\n" + member("/", table) + member("obj.o/", obj)

    def indexed_archive(objects):
        names = [(name, index) for index, (_, symbols) in enumerate(objects) for name in symbols]
        index_size = 4 + len(names) * 4 + sum(len(name) + 1 for name, _ in names)
        cursor = 8 + len(member("/", bytes(index_size)))
        offsets = []
        encoded_members = []
        for index, (data, _) in enumerate(objects):
            offsets.append(cursor)
            encoded = member(f"obj{index}.o/", data)
            encoded_members.append(encoded)
            cursor += len(encoded)
        table = (struct.pack(">I", len(names)) +
                 b"".join(struct.pack(">I", offsets[index]) for _, index in names) +
                 b"".join(name + b"\0" for name, _ in names))
        return b"!<arch>\n" + member("/", table) + b"".join(encoded_members)

    def coff_archive(*, obj=None, second_name=b"foo", second_member=1, long_name=False):
        names = member("//", b"long-coff-object.obj\0") if long_name else b""
        first_size = len(member("/", struct.pack(">II", 1, 0) + b"foo\0"))
        second_size = len(member("/", struct.pack("<IIIH", 1, 0, 1, 1) + second_name + b"\0"))
        offset = 8 + first_size + second_size + len(names)
        first = struct.pack(">II", 1, offset) + b"foo\0"
        second = struct.pack("<IIIH", 1, offset, 1, second_member) + second_name + b"\0"
        return (b"!<arch>\n" + member("/", first) + member("/", second) + names +
                member("/0" if long_name else "obj.o/", object_file() if obj is None else obj))

    def coff_two_members(second_member):
        first_obj = member("one.o/", object_file())
        second_data = bytearray(object_file())
        second_data[61:64] = b"bar"
        second_obj = member("two.o/", second_data)
        first_size = len(member("/", struct.pack(">II", 1, 0) + b"foo\0"))
        second_size = len(member("/", struct.pack("<IIIIH", 2, 0, 0, 1, second_member) + b"foo\0"))
        first_offset = 8 + first_size + second_size
        second_offset = first_offset + len(first_obj)
        first = struct.pack(">II", 1, first_offset) + b"foo\0"
        second = struct.pack("<IIIIH", 2, first_offset, second_offset, 1, second_member) + b"foo\0"
        return b"!<arch>\n" + member("/", first) + member("/", second) + first_obj + second_obj

    cases = (
        ("valid", archive(object_file()), True),
        ("wrong-architecture", archive(object_file(machine=0xAA64)), False),
        ("data-symbol", archive(object_file(code=False, function=False)), False),
        ("wrong-index", archive(object_file(), index_name=b"bar"), False),
        ("invalid-index-offset", archive(object_file(), index_offset=81), False),
        ("ordinary-section", archive(section_object(b".allowed")), True),
        ("long-ordinary-section", archive(section_object(b".allowed", long_name=True)), True),
        ("uninitialized-data", archive(uninitialized_object()), True),
        ("uninitialized-function", archive(uninitialized_function()), False),
        ("weak-function-provider", archive(weak_alias()), True),
        ("weak-alias-to-auxiliary", archive(weak_alias(target=1)), False),
        ("weak-alias-out-of-range", archive(weak_alias(target=3)), False),
        ("weak-alias-not-indexed", archive(weak_alias(), index_name=b"bar"), False),
        ("linker-directives", archive(section_object(b".drectve")), False),
        ("long-linker-directives", archive(section_object(b".drectve", long_name=True)), False),
        ("coff-two-indexes", coff_archive(), True),
        ("coff-long-name", coff_archive(long_name=True), True),
        ("coff-two-members", coff_two_members(1), True),
        ("coff-wrong-provider-index", coff_two_members(2), False),
        ("coff-mismatched-indexes", coff_archive(second_name=b"bar"), False),
        ("coff-invalid-member-index", coff_archive(second_member=0), False),
        ("coff-truncated-index", coff_archive()[:100], False),
        ("truncated", archive(object_file())[:-2], False),
    )
    for name, data, expected in cases:
        path = root / f"coff-{name}.a"
        path.write_bytes(data)
        status, text = run_command([probe, path, "foo"], root)
        if (status == 0) != expected:
            raise RuntimeError(f"COFF archive test {name!r} produced unexpected status {status}: {text}")

    for name, data, expected in (
        ("unrelated", object_file(), True),
        ("function-shadow", object_file(), False),
        ("weak-alias", weak_alias(), False),
        ("directives", section_object(b".drectve"), False),
        ("long-directives", section_object(b".drectve", long_name=True), False),
        ("truncated", object_file()[:-1], False),
    ):
        path = root / f"generated-{name}.o"
        path.write_bytes(data)
        symbol = "other" if name == "unrelated" else "foo"
        status, text = run_command([probe, path, symbol, "generated"], root)
        if (status == 0) != expected:
            raise RuntimeError(f"Generated COFF object test {name!r} failed: {text}")

    allocation_probe = root / "coff-allocation-probe.exe"
    status, text = run_command(
        [tcc, "-std=c99", "-I", driver, "-o", allocation_probe,
         FIXTURES / "linux_native_archive_probe.c"], root)
    if status:
        raise RuntimeError(f"Could not build COFF allocation probe: {text}")
    path = root / "coff-allocation.a"
    path.write_bytes(coff_archive(long_name=True))
    status, text = run_command([allocation_probe, path, "foo", "coff", "0"], root)
    if status:
        raise RuntimeError(f"COFF allocation probe failed: {text}")
    result = tuple(map(int, text.split()))
    if result[:2] != (1, 1) or result[2] == 0:
        raise RuntimeError(f"COFF allocation probe did not inspect the provider: {text}")
    for failure in range(1, result[2] + 1):
        status, text = run_command([allocation_probe, path, "foo", "coff", str(failure)], root)
        if status or int(text.split()[0]) != 0:
            raise RuntimeError(f"COFF allocation failure {failure} was not cleaned up: {text}")

    if clang:
        flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu", f"--sysroot={sysroot}"]
        clang_env = windows_clang_environment(clang)
        witness_source, witness_exe = root / "witness.c", root / "witness.exe"
        begin = ",".join(str(i) for i in range(32))
        end = ",".join(str(i ^ 255) for i in range(32))
        witness_source.write_text(
            "void foo(void) {} void bar(void) {} "
            "struct witness { unsigned char begin[32]; void (*a)(void); void (*b)(void); "
            "void (*c)(void); void (*d)(void); unsigned char end[32]; }; "
            f"__attribute__((used)) struct witness record = {{{{{begin}}}, foo, foo, bar, bar, {{{end}}}}}; "
            "int main(void) { return 0; }", encoding="utf-8")
        status, text = run_command(
            [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
             "-static", "-Wl,--dynamicbase", witness_source, "-o", witness_exe], root, clang_env)
        if status:
            raise RuntimeError(f"Could not link PE witness fixture: {text}")
        witness = witness_exe.read_bytes()
        marker = bytes(range(32))
        record = witness.find(marker)
        if record < 0:
            raise RuntimeError("PE witness marker not found")
        pe = struct.unpack_from("<I", witness, 60)[0]
        optional = pe + 24
        section_count = struct.unpack_from("<H", witness, pe + 6)[0]
        sections = optional + struct.unpack_from("<H", witness, pe + 20)[0]

        def image_offset(rva):
            for section_index in range(section_count):
                section = sections + section_index * 40
                address, size, raw = struct.unpack_from("<III", witness, section + 12)
                if address <= rva < address + size:
                    return raw + rva - address
            raise RuntimeError(f"PE witness RVA not mapped: {rva}")

        record_rva = None
        for section_index in range(section_count):
            section = sections + section_index * 40
            address, size, raw = struct.unpack_from("<III", witness, section + 12)
            if raw <= record < raw + size:
                record_rva = address + record - raw
                break
        if record_rva is None:
            raise RuntimeError("PE witness record is not in a section")
        reloc_rva, reloc_size = struct.unpack_from("<II", witness, optional + 152)
        reloc_offset = image_offset(reloc_rva)
        relocation_entries = {}
        cursor = 0
        while cursor < reloc_size:
            page, block = struct.unpack_from("<II", witness, reloc_offset + cursor)
            if block < 8 or cursor + block > reloc_size:
                raise RuntimeError("Invalid fixture relocation block")
            for offset in range(cursor + 8, cursor + block, 2):
                entry = struct.unpack_from("<H", witness, reloc_offset + offset)[0]
                if entry >> 12:
                    relocation_entries[page + (entry & 0xFFF)] = reloc_offset + offset
            cursor += block
        required_relocations = [record_rva + 32 + i * 8 for i in range(4)]
        if any(rva not in relocation_entries for rva in required_relocations):
            raise RuntimeError("PE witness fixture lacks expected relocations")

        def verify_witness(name, content, expected):
            path = root / f"witness-{name}.exe"
            path.write_bytes(content)
            status, text = run_command([probe, path, "2", "verify-pe"], root)
            if (status == 0) != expected:
                raise RuntimeError(f"PE witness test {name!r} failed: {text}")

        verify_witness("valid", witness, True)
        status, text = run_command([allocation_probe, witness_exe, "2", "witness", "0"], root)
        if status:
            raise RuntimeError(f"PE witness allocation probe failed: {text}")
        witness_allocations = tuple(map(int, text.split()))
        if witness_allocations[0] != 1 or not witness_allocations[2]:
            raise RuntimeError(f"PE witness allocation probe did not verify the image: {text}")
        for failure in range(1, witness_allocations[2] + 1):
            status, text = run_command([allocation_probe, witness_exe, "2", "witness", str(failure)], root)
            if status or int(text.split()[0]) != 0:
                raise RuntimeError(f"PE witness allocation failure {failure} was not cleaned up: {text}")
        changed = bytearray(witness)
        changed[record + 40] ^= 1
        verify_witness("different-provider", changed, False)
        changed = bytearray(witness)
        image_base = struct.unpack_from("<Q", witness, optional + 24)[0]
        struct.pack_into("<QQ", changed, record + 32, image_base + record_rva, image_base + record_rva)
        verify_witness("non-code-address", changed, False)
        changed = bytearray(witness)
        struct.pack_into("<H", changed, relocation_entries[required_relocations[1]], 0)
        verify_witness("missing-relocation", changed, False)
        changed = bytearray(witness)
        at = relocation_entries[required_relocations[0]]
        struct.pack_into("<H", changed, at, struct.unpack_from("<H", witness, at)[0] + 1)
        verify_witness("misaligned-relocation", changed, False)
        changed = bytearray(witness)
        struct.pack_into("<H", changed, optional + 70,
                         struct.unpack_from("<H", witness, optional + 70)[0] & ~0x40)
        verify_witness("no-aslr", changed, False)
        verify_witness("duplicate-marker", witness + witness[record:record + 96], False)
        verify_witness("truncated", witness[:record + 50], False)
        source, obj = root / "coff-provider.c", root / "coff-provider.o"
        marked = root / "coff-marked.o"
        witness_main = root / "coff-marked-main.c"
        witness_program = root / "coff-marked-main.exe"
        witness_template = (
            "volatile int counter; VO4_TEST_DEFINITION "
            "extern void foo(void); extern void __vo4_probe_0(void); "
            "struct witness { unsigned char begin[32]; void (*a)(void); void (*b)(void); "
            "unsigned char end[32]; }; "
            f"__attribute__((used)) struct witness record = {{{{{begin}}}, foo, __vo4_probe_0, {{{end}}}}}; "
            "int main(void) { foo(); return 0; }")
        for name, definition, override, expected in (
            ("strong", "extern volatile int counter; void foo(void) { counter = 1; }", "", True),
            ("weak", "extern volatile int counter; __attribute__((weak)) void foo(void) { counter = 2; }",
             "", True),
            ("overridden-weak", "extern volatile int counter; __attribute__((weak)) void foo(void) { counter = 2; }",
             "void foo(void) { counter = 1; }", False),
        ):
            source.write_text(definition, encoding="utf-8")
            status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
            if status:
                raise RuntimeError(f"Could not compile COFF {name} witness provider: {text}")
            status, text = run_command([probe, obj, "foo", "mark", marked], root)
            if status:
                raise RuntimeError(f"Could not mark COFF {name} witness provider: {text}")
            witness_main.write_text(witness_template.replace("VO4_TEST_DEFINITION", override), encoding="utf-8")
            status, text = run_command(
                [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
                 "-static", "-Wl,--dynamicbase", witness_main, marked, "-o", witness_program], root, clang_env)
            if status:
                raise RuntimeError(f"Could not link COFF {name} witness: {text}")
            status, text = run_command([probe, witness_program, "1", "verify-pe"], root)
            if (status == 0) != expected:
                raise RuntimeError(f"COFF {name} witness verification failed: {text}")
        status, text = run_command([allocation_probe, obj, "foo", "mark", "0"], root)
        if status:
            raise RuntimeError(f"COFF witness marking allocation probe failed: {text}")
        mark_allocations = tuple(map(int, text.split()))
        if mark_allocations[0] != 1 or not mark_allocations[2]:
            raise RuntimeError(f"COFF witness marking did not succeed: {text}")
        for failure in range(1, mark_allocations[2] + 1):
            status, text = run_command([allocation_probe, obj, "foo", "mark", str(failure)], root)
            if status or int(text.split()[0]) != 0:
                raise RuntimeError(f"COFF witness marking allocation failure {failure} leaked: {text}")
        original_object = obj.read_bytes()
        object_sections = struct.unpack_from("<H", original_object, 2)[0]
        code_section = next((20 + i * 40 for i in range(object_sections)
                             if original_object[20 + i * 40:28 + i * 40].rstrip(b"\0") == b".text"), None)
        if code_section is None:
            raise RuntimeError("COFF witness provider has no text section")
        changed = bytearray(original_object)
        struct.pack_into("<I", changed, code_section + 36,
                         struct.unpack_from("<I", changed, code_section + 36)[0] | 0x1000)
        invalid_object = root / "coff-comdat.o"
        invalid_object.write_bytes(changed)
        marked.write_bytes(b"preserve")
        status, text = run_command([probe, invalid_object, "foo", "mark", marked], root)
        if status == 0 or marked.read_bytes() != b"preserve":
            raise RuntimeError(f"COFF COMDAT witness was not rejected safely: {text}")
        relocation_offset = struct.unpack_from("<I", original_object, code_section + 24)[0]
        relocation_count = struct.unpack_from("<H", original_object, code_section + 32)[0]
        if not relocation_offset or not relocation_count:
            raise RuntimeError("COFF witness provider has no relocation")
        changed = bytearray(original_object)
        struct.pack_into("<I", changed, relocation_offset + 4, struct.unpack_from("<I", changed, 12)[0])
        invalid_object.write_bytes(changed)
        status, text = run_command([probe, invalid_object, "foo", "mark", marked], root)
        if status == 0 or marked.read_bytes() != b"preserve":
            raise RuntimeError(f"COFF out-of-range relocation was not rejected safely: {text}")
        source.write_text("void foo(void) {} void bar(void) {}", encoding="utf-8")
        status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
        if status:
            raise RuntimeError(f"Could not compile multi-symbol COFF witness: {text}")
        status, text = run_command([probe, obj, "foo", "mark-two", marked], root)
        if status:
            raise RuntimeError(f"Could not mark multi-symbol COFF witness: {text}")
        witness_main.write_text(
            "extern void foo(void), bar(void), __vo4_probe_0(void), __vo4_probe_2(void); "
            "struct witness { unsigned char begin[32]; void (*a)(void); void (*b)(void); "
            "void (*c)(void); void (*d)(void); unsigned char end[32]; }; "
            f"__attribute__((used)) struct witness record = {{{{{begin}}}, foo, __vo4_probe_0, "
            f"bar, __vo4_probe_2, {{{end}}}}}; int main(void) {{ return 0; }}", encoding="utf-8")
        status, text = run_command(
            [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
             "-static", "-Wl,--dynamicbase", witness_main, marked, "-o", witness_program], root, clang_env)
        if status:
            raise RuntimeError(f"Could not link multi-symbol COFF witness: {text}")
        status, text = run_command([probe, witness_program, "2", "verify-pe"], root)
        if status:
            raise RuntimeError(f"Multi-symbol COFF witness failed: {text}")
        witness_main.write_text(
            "extern void foo(void), bar(void), __vo4_probe_0(void), __vo4_probe_1(void); extern int helper(void); "
            "struct witness { unsigned char begin[32]; void (*a)(void); void (*b)(void); "
            "void (*c)(void); void (*d)(void); unsigned char end[32]; }; "
            f"__attribute__((used)) struct witness record = {{{{{begin}}}, foo, __vo4_probe_0, "
            f"bar, __vo4_probe_1, {{{end}}}}}; int main(void) {{ return helper() != 9; }}", encoding="utf-8")
        input_archive, marked_archive = root / "witness-input.a", root / "witness-marked.a"
        combined_object = obj.read_bytes()
        source.write_text("void foo(void) {}", encoding="utf-8")
        status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
        if status:
            raise RuntimeError(f"Could not compile first COFF archive witness member: {text}")
        first_object = obj.read_bytes()
        source.write_text("void bar(void) {}", encoding="utf-8")
        status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
        if status:
            raise RuntimeError(f"Could not compile second COFF archive witness member: {text}")
        second_object = obj.read_bytes()
        source.write_text("int helper(void) { return 9; }", encoding="utf-8")
        status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
        if status:
            raise RuntimeError(f"Could not compile auxiliary COFF archive witness member: {text}")
        helper_object = obj.read_bytes()
        for name, content in (
            ("same-member", indexed_archive([(combined_object, [b"foo", b"bar"]), (helper_object, [b"helper"])])),
            ("different-members", indexed_archive([(first_object, [b"foo"]), (second_object, [b"bar"]),
                                                    (helper_object, [b"helper"])])),
        ):
            input_archive.write_bytes(content)
            status, text = run_command([probe, input_archive, "foo", "mark-archive-two", marked_archive], root)
            if status:
                raise RuntimeError(f"Could not mark COFF archive {name}: {text}")
            status, text = run_command(
                [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
                 "-static", "-Wl,--dynamicbase", witness_main, marked_archive, "-o", witness_program],
                root, clang_env)
            if status:
                raise RuntimeError(f"Could not link marked COFF archive {name}: {text}")
            status, text = run_command([probe, witness_program, "2", "verify-pe"], root)
            if status:
                raise RuntimeError(f"Marked COFF archive {name} witness failed: {text}")
            status, text = run_command([witness_program], root)
            if status:
                raise RuntimeError(f"Marked COFF archive {name} lost an auxiliary index: {text}")
        input_archive.write_bytes(coff_archive(obj=first_object, long_name=True))
        status, text = run_command([probe, input_archive, "foo", "mark-archive-offset", marked_archive], root)
        if status:
            raise RuntimeError(f"Could not mark COFF archive with a global witness index: {text}")
        witness_main.write_text(
            "extern void foo(void), __vo4_probe_1(void); "
            "struct witness { unsigned char begin[32]; void (*a)(void); void (*b)(void); "
            "unsigned char end[32]; }; "
            f"__attribute__((used)) struct witness record = {{{{{begin}}}, foo, __vo4_probe_1, "
            f"{{{end}}}}}; int main(void) {{ return 0; }}", encoding="utf-8")
        status, text = run_command(
            [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
             "-static", "-Wl,--dynamicbase", witness_main, marked_archive, "-o", witness_program],
            root, clang_env)
        if status:
            raise RuntimeError(f"Could not link globally indexed COFF witness: {text}")
        status, text = run_command([probe, witness_program, "1", "verify-pe"], root)
        if status:
            raise RuntimeError(f"Globally indexed COFF witness failed: {text}")
        status, text = run_command([probe, input_archive, "foo", "mark-archive-empty", marked_archive], root)
        if status:
            raise RuntimeError(f"Could not inspect a COFF archive without selected providers: {text}")
        source.write_text(
            "extern volatile int counter; __attribute__((weak)) void foo(void) { counter = 2; } "
            "void force(void) {}", encoding="utf-8")
        status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
        if status:
            raise RuntimeError(f"Could not compile weak COFF archive witness: {text}")
        input_archive.write_bytes(indexed_archive([(obj.read_bytes(), [b"foo", b"force"])]))
        status, text = run_command([probe, input_archive, "foo", "mark-archive", marked_archive], root)
        if status:
            raise RuntimeError(f"Could not mark weak COFF archive witness: {text}")
        for name, override, expected in (
            ("weak", "", True), ("overridden-weak", "void foo(void) { counter = 1; }", False),
        ):
            witness_main.write_text(witness_template.replace("VO4_TEST_DEFINITION", override), encoding="utf-8")
            status, text = run_command(
                [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
                 "-static", "-Wl,--dynamicbase", witness_main, marked_archive, "-o", witness_program],
                root, clang_env)
            if status:
                raise RuntimeError(f"Could not link {name} COFF archive witness: {text}")
            status, text = run_command([probe, witness_program, "1", "verify-pe"], root)
            if (status == 0) != expected:
                raise RuntimeError(f"{name} COFF archive witness verification failed: {text}")
        vo4_source, vo4_header = root / "witness-program.vo4", root / "witness-api.h"
        vo4_c, vo4_object = root / "witness-program.c", root / "witness-program.o"
        vo4_source.write_text(
            'extern "C" int64 foo(int64 v_value); void main() { unsafe { print(foo(1)); } }',
            encoding="utf-8")
        vo4_header.write_text("#include <stdint.h>\nint64_t foo(int64_t value);\n", encoding="utf-8")
        status, text = run_command(
            [compiler, "--emit-c", "--c-header", vo4_header, vo4_source, vo4_c], root)
        if status:
            raise RuntimeError(f"Could not generate Vo4 native witness fixture: {text}")
        status, text = run_command([clang, *flags, "-std=c99", "-c", vo4_c, "-o", vo4_object], root, clang_env)
        if status:
            raise RuntimeError(f"Could not compile Vo4 native witness fixture: {text}")
        status, text = run_command([probe, vo4_object, "foo", "generated"], root)
        if status:
            raise RuntimeError(f"Generated Vo4 COFF object failed native inspection: {text}")
        source.write_text("#include <stdint.h>\nint64_t foo(int64_t value) { return value + 41; }\n",
                          encoding="utf-8")
        status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
        if status:
            raise RuntimeError(f"Could not compile Vo4 native witness provider: {text}")
        input_archive.write_bytes(indexed_archive([(obj.read_bytes(), [b"foo"])]))
        status, text = run_command([probe, input_archive, "foo", "mark-archive", marked_archive], root)
        if status:
            raise RuntimeError(f"Could not mark Vo4 native witness provider: {text}")
        witness_assembly = root / "coff-witness.s"
        status, text = run_command([probe, vo4_object, "foo", "write-assembly", witness_assembly], root)
        if status:
            raise RuntimeError(f"Could not write Vo4 native witness assembly: {text}")
        status, text = run_command(
            [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
             "-static", "-Wl,--dynamicbase", "-Wl,--icf=none", "-Wl,--no-gc-sections",
             vo4_object, witness_assembly, marked_archive, "-o", witness_program], root, clang_env)
        if status:
            raise RuntimeError(f"Could not link Vo4 native witness fixture: {text}")
        status, text = run_command([probe, witness_program, "1", "verify-pe"], root)
        if status:
            raise RuntimeError(f"Vo4 native witness verification failed: {text}")
        status, text = run_command([witness_program], root)
        if status or text != "42":
            raise RuntimeError(f"Vo4 native witness execution failed: {text}")
        status, text = run_command([probe, vo4_object, "bad\nsymbol", "write-assembly", witness_assembly], root)
        if status == 0:
            raise RuntimeError(f"Invalid native witness assembly symbol was accepted: {text}")
        status, text = run_command([probe, vo4_object, "unused", "write-unicode", witness_assembly], root)
        if status:
            raise RuntimeError(f"Could not write Unicode native witness assembly: {text}")
        unicode_name = "caf\u00e9"
        source.write_text(
            f'void {unicode_name}(void) {{}} __attribute__((alias("{unicode_name}"))) '
            f'void __vo4_probe_0(void); int main(void) {{ {unicode_name}(); return 0; }}',
            encoding="utf-8")
        status, text = run_command(
            [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
             "-static", "-Wl,--dynamicbase", "-Wl,--icf=none", "-Wl,--no-gc-sections",
             source, witness_assembly, "-o", witness_program], root, clang_env)
        if status:
            raise RuntimeError(f"Could not link Unicode native witness: {text}")
        status, text = run_command([probe, witness_program, "1", "verify-pe"], root)
        if status:
            raise RuntimeError(f"Unicode native witness verification failed: {text}")
        input_archive.write_bytes(coff_archive(obj=first_object, long_name=True))
        status, text = run_command([allocation_probe, input_archive, "foo", "archive-mark", "0"], root)
        if status:
            raise RuntimeError(f"COFF archive marking allocation probe failed: {text}")
        archive_allocations = tuple(map(int, text.split()))
        if archive_allocations[0] != 1 or not archive_allocations[2]:
            raise RuntimeError(f"COFF archive marking did not succeed: {text}")
        for failure in range(1, archive_allocations[2] + 1):
            status, text = run_command([allocation_probe, input_archive, "foo", "archive-mark", str(failure)], root)
            if status or int(text.split()[0]) != 0:
                raise RuntimeError(f"COFF archive allocation failure {failure} leaked: {text}")
        source.write_text("void foo(void) {} void __vo4_probe_0(void) {}", encoding="utf-8")
        status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
        if status:
            raise RuntimeError(f"Could not compile COFF witness collision fixture: {text}")
        status, text = run_command([probe, obj, "foo", "mark", marked], root)
        if status == 0:
            raise RuntimeError(f"COFF witness symbol collision was accepted: {text}")
        input_archive.write_bytes(indexed_archive([(first_object, [b"foo"]), (obj.read_bytes(), [])]))
        status, text = run_command([probe, input_archive, "foo", "mark-archive", marked_archive], root)
        if status == 0:
            raise RuntimeError(f"COFF witness collision in another archive member was accepted: {text}")
        status, text = run_command([probe, input_archive, "foo", "mark-archive-empty", marked_archive], root)
        if status == 0:
            raise RuntimeError(f"COFF witness collision in a dependency archive was accepted: {text}")
        for name, definition, symbol, expected in (
            ("external", "extern int foo(void); int use(void) { return foo(); }", "foo", True),
            ("import", "__declspec(dllimport) int foo(void); int use(void) { return foo(); }", "foo", True),
            ("exact-import-name-external", "extern int __imp_foo; int use(void) { return __imp_foo; }",
             "__imp_foo", True),
            ("function-shadow", "int foo(void) { return 1; }", "foo", False),
            ("local-shadow", "static int foo(void) { return 1; } int use(void) { return foo(); }", "foo", False),
            ("weak-shadow", "__attribute__((weak)) int foo(void) { return 1; }", "foo", False),
            ("common-shadow", "int foo;", "foo", False),
            ("import-shadow", "void *__imp_foo;", "foo", False),
            ("exact-import-name-shadow", "void *__imp_foo;", "__imp_foo", False),
            ("directives", "__declspec(dllexport) int other(void) { return 1; }", "foo", False),
            ("assembly-directives",
             '__asm__(".section .drectve,\\"yn\\"\\n.ascii \\" /DEFAULTLIB:unwanted.lib\\"\\n.text\\n");'
             "int other(void) { return 1; }",
             "foo", False),
        ):
            source.write_text(definition, encoding="utf-8")
            status, text = run_command([clang, *flags, "-fcommon", "-c", source, "-o", obj], root, clang_env)
            if status:
                raise RuntimeError(f"Could not compile generated COFF {name} fixture: {text}")
            status, text = run_command([probe, obj, symbol, "generated"], root)
            if (status == 0) != expected:
                raise RuntimeError(f"Real generated COFF {name} inspection failed: {text}")
        source.write_text("__declspec(dllexport) int other(void) { return 42; }", encoding="utf-8")
        status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
        if status:
            raise RuntimeError(f"Could not compile generated DLL export fixture: {text}")
        for export, expected in (("other", True), ("missing", False)):
            status, text = run_command([probe, obj, "foo", "generated-dll", export], root)
            if (status == 0) != expected:
                raise RuntimeError(f"Generated COFF export allowlist test {export!r} failed: {text}")
        dll = root / "coff-export-check.dll"
        status, text = run_command(
            [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
             "-static", "-shared", obj, "-o", dll], root, clang_env)
        if status:
            raise RuntimeError(f"Could not link generated COFF DLL export fixture: {text}")
        cli_header = root / "clang-native-api.h"
        cli_source = root / "clang-native.vo4"
        cli_executable = root / ("clang-native.exe" if os.name == "nt" else "clang-native")
        cli_header.write_text("#include <stdint.h>\nint other(void);\n", encoding="utf-8")
        cli_source.write_text(
            'extern "C" c_int other(); void main() { unsafe { print(other()); } }', encoding="utf-8")
        status, text = run_command(
            [compiler, "--c-header", cli_header, "--native-lib", dll, cli_source], root)
        if status:
            raise RuntimeError(f"Vo4 Clang native DLL build failed: {text}")
        status, text = run_command([cli_executable], root)
        if status or text.strip() != "42":
            raise RuntimeError(f"Vo4 Clang native DLL executable failed: {text}")
        cli_provider_source = root / "clang-native-provider.c"
        cli_provider_object = root / "clang-native-provider.o"
        cli_archive = root / "clang-native-provider.a"
        cli_provider_source.write_text("int other(void) { return 73; }\n", encoding="utf-8")
        status, text = run_command([clang, *flags, "-c", cli_provider_source, "-o", cli_provider_object],
                                   root, clang_env)
        if status:
            raise RuntimeError(f"Could not compile Vo4 COFF provider archive: {text}")
        cli_archive.write_bytes(indexed_archive([(cli_provider_object.read_bytes(), [b"other"])]))
        status, text = run_command(
            [compiler, "--c-header", cli_header, "--native-lib", cli_archive, cli_source], root)
        if status:
            raise RuntimeError(f"Vo4 Clang native COFF archive build failed: {text}")
        status, text = run_command([cli_executable], root)
        if status or text.strip() != "73":
            raise RuntimeError(f"Vo4 Clang native COFF archive executable failed: {text}")
        status, text = run_command(
            [sys.executable, "-c", "import ctypes, sys; sys.exit(ctypes.CDLL(sys.argv[1]).other() != 42)", dll],
            root)
        if status:
            raise RuntimeError(f"Generated COFF DLL export fixture failed: {text}")
        source.write_text("__declspec(dllexport) int extra(void) { return 1; }\n"
                          "__declspec(dllexport) int other(void) { return 42; }", encoding="utf-8")
        status, text = run_command(
            [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
             "-static", "-shared", source, "-o", dll], root, clang_env)
        if status:
            raise RuntimeError(f"Could not link DLL export isolation fixture: {text}")
        isolated = root / "coff-isolated.dll"
        status, text = run_command([probe, dll, "missing", "isolate", isolated], root)
        if status == 0 or isolated.exists():
            raise RuntimeError(f"DLL export isolation accepted a missing export: {text}")
        status, text = run_command([probe, dll, "other", "isolate", isolated], root)
        if status:
            raise RuntimeError(f"Could not isolate Clang DLL exports: {text}")
        check_exports = (
            "import ctypes, sys\n"
            "dll = ctypes.CDLL(sys.argv[1])\n"
            "get = ctypes.windll.kernel32.GetProcAddress\n"
            "get.argtypes = [ctypes.c_void_p, ctypes.c_void_p]\n"
            "get.restype = ctypes.c_void_p\n"
            "assert dll.other() == 42\n"
            "assert hasattr(dll, 'extra') == bool(int(sys.argv[2]))\n"
            "assert bool(get(dll._handle, 1)) == bool(int(sys.argv[2]))\n"
        )
        for path, extra in ((dll, "1"), (isolated, "0")):
            status, text = run_command([sys.executable, "-c", check_exports, path, extra], root)
            if status:
                raise RuntimeError(f"Clang DLL export isolation failed: {text}")
        main, executable = root / "dll-client.c", root / "dll-client.exe"
        main.write_text("extern int other(void); int main(void) { return other() != 42; }\n",
                        encoding="utf-8")
        status, text = run_command(
            [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
             "-static", main, dll, "-o", executable], root, clang_env)
        if status:
            raise RuntimeError(f"Could not link Clang DLL provider: {text}")
        for provider, expected in ((dll.name, True), ("wrong.dll", False)):
            status, text = run_command([probe, executable, "other", "verify-import", provider], root)
            if (status == 0) != expected:
                raise RuntimeError(f"Clang DLL import provider check failed: {text}")
        status, text = run_command([executable], root)
        if status:
            raise RuntimeError(f"Clang DLL provider execution failed: {text}")
        dll_witness = root / "dll-witness.s"
        status, text = run_command([probe, dll, "other", "write-dll", dll_witness], root)
        if status:
            raise RuntimeError(f"Could not write DLL provider witness: {text}")
        for name, declaration, definition, expected in (
            ("direct", "extern int other(void);", "", True),
            ("dllimport", "__declspec(dllimport) int other(void);", "", True),
            ("shadowed", "extern int other(void);", "int other(void) { return 7; }", False),
        ):
            main.write_text(f"{declaration} {definition} int main(void) {{ return other() != "
                            f"{42 if expected else 7}; }}\n", encoding="utf-8")
            status, text = run_command(
                [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
                 "-static", "-Wl,--dynamicbase",
                 *(["-Wl,--allow-multiple-definition"] if name == "shadowed" else []),
                 main, dll_witness, dll, "-o", executable], root, clang_env)
            if status:
                raise RuntimeError(f"Could not link {name} DLL witness: {text}")
            status, text = run_command([executable], root)
            if status:
                raise RuntimeError(f"{name} DLL witness executable failed: {text}")
            status, text = run_command([probe, executable, "other", "verify-import", dll.name], root)
            if status:
                raise RuntimeError(f"{name} DLL fixture did not retain the expected import: {text}")
            for provider, accepted in ((dll.name, expected), ("wrong.dll", False)):
                status, text = run_command([probe, executable, "other", "verify-dll", provider], root)
                if (status == 0) != accepted:
                    raise RuntimeError(f"{name} DLL witness provider check failed: {text}")
            if name == "direct":
                image = executable.read_bytes()
                record = image.find(bytes(range(32)))
                if record < 0:
                    raise RuntimeError("DLL witness marker not found")
                tampered = root / "dll-witness-tampered.exe"
                pe_offset = struct.unpack_from("<I", image, 60)[0]
                opt = pe_offset + 24
                base = struct.unpack_from("<Q", image, opt + 24)[0]
                thunk_rva = struct.unpack_from("<Q", image, record + 32)[0] - base
                sections_start = opt + struct.unpack_from("<H", image, pe_offset + 20)[0]
                thunk_offset = None
                for i in range(struct.unpack_from("<H", image, pe_offset + 6)[0]):
                    address, size, raw = struct.unpack_from("<III", image, sections_start + i * 40 + 12)
                    if address <= thunk_rva and thunk_rva + 6 <= address + size:
                        thunk_offset = raw + thunk_rva - address
                        break
                if thunk_offset is None:
                    raise RuntimeError("DLL witness thunk is not in a section")
                for case, offset in (("slot", record + 40), ("thunk", thunk_offset),
                                     ("displacement", thunk_offset + 2), ("marker", record + 48)):
                    changed = bytearray(image)
                    changed[offset] ^= 1
                    tampered.write_bytes(changed)
                    status, text = run_command([probe, tampered, "other", "verify-dll", dll.name], root)
                    if status == 0:
                        raise RuntimeError(f"DLL witness accepted a changed {case}: {text}")
                for case, name_bytes in (("library", dll.name.encode("ascii") + b"\0"),
                                         ("symbol", b"other\0")):
                    name_offset = image.find(name_bytes)
                    if name_offset < 0:
                        raise RuntimeError(f"DLL witness import {case} was not found")
                    changed = bytearray(image)
                    changed[name_offset] ^= 1
                    tampered.write_bytes(changed)
                    status, text = run_command([probe, tampered, "other", "verify-dll", dll.name], root)
                    if status == 0:
                        raise RuntimeError(f"DLL witness accepted a changed import {case}: {text}")
                def dll_image_offset(rva, length):
                    for i in range(struct.unpack_from("<H", image, pe_offset + 6)[0]):
                        section = sections_start + i * 40
                        address, size, raw = struct.unpack_from("<III", image, section + 12)
                        if address <= rva and rva + length <= address + size:
                            return raw + rva - address, section
                    raise RuntimeError(f"DLL witness RVA {rva:#x} is not backed by file data")

                import_rva = struct.unpack_from("<I", image, opt + 120)[0]
                import_offset, _ = dll_image_offset(import_rva, 20)
                slot_rva = struct.unpack_from("<Q", image, record + 40)[0] - base
                entry = import_offset
                other_entry = None
                while True:
                    original, _, _, library_rva, first = struct.unpack_from("<IIIII", image, entry)
                    if not any(image[entry:entry + 20]):
                        raise RuntimeError("DLL witness import slot was not found")
                    library_offset, _ = dll_image_offset(library_rva, len(dll.name) + 1)
                    if image[library_offset:library_offset + len(dll.name) + 1] == dll.name.encode("ascii") + b"\0":
                        lookup_offset, _ = dll_image_offset(original + slot_rva - first, 8)
                        value = struct.unpack_from("<Q", image, lookup_offset)[0]
                        if value < 0x100000000:
                            name_offset, _ = dll_image_offset(value + 2, 6)
                            if image[name_offset:name_offset + 6] == b"other\0":
                                break
                    other_entry = entry
                    entry += 20
                relocation_rva, relocation_size = struct.unpack_from("<II", image, opt + 152)
                relocation_offset, relocation_section = dll_image_offset(relocation_rva, relocation_size)
                section_address, section_raw_size = struct.unpack_from("<II", image, relocation_section + 12)
                if relocation_rva + relocation_size + 12 > section_address + section_raw_size:
                    raise RuntimeError("DLL witness relocation section has no room for adversarial fixtures")
                for case, target in (("thunk", thunk_rva), ("descriptor", import_rva),
                                     ("lookup", original + slot_rva - first), ("headers", 0x20)):
                    changed = bytearray(image)
                    struct.pack_into("<IIHH", changed, relocation_offset + relocation_size,
                                     target & ~0xFFF, 12, 0xA000 | (target & 0xFFF), 0)
                    struct.pack_into("<I", changed, opt + 156, relocation_size + 12)
                    virtual_size = struct.unpack_from("<I", changed, relocation_section + 8)[0]
                    required = relocation_rva - section_address + relocation_size + 12
                    struct.pack_into("<I", changed, relocation_section + 8, max(virtual_size, required))
                    tampered.write_bytes(changed)
                    status, text = run_command([probe, tampered, "other", "verify-dll", dll.name], root)
                    if status == 0:
                        raise RuntimeError(f"DLL witness accepted a relocation into {case}: {text}")
                if other_entry is None:
                    other_entry = entry + 20
                    if not any(image[other_entry:other_entry + 20]):
                        raise RuntimeError("DLL witness has no second import descriptor")
                iat_rva, iat_size = struct.unpack_from("<II", image, opt + 208)
                if slot_rva >= iat_rva + 4:
                    overlapping_slot = slot_rva - 4
                elif slot_rva + 12 <= iat_rva + iat_size:
                    overlapping_slot = slot_rva + 4
                else:
                    raise RuntimeError("DLL witness IAT has no room for an overlapping-slot test")
                changed = bytearray(image)
                struct.pack_into("<I", changed, other_entry + 16, overlapping_slot)
                tampered.write_bytes(changed)
                status, text = run_command([probe, tampered, "other", "verify-dll", dll.name], root)
                if status == 0:
                    raise RuntimeError(f"DLL witness accepted overlapping import slots: {text}")
                status, text = run_command([probe, executable, "extra", "verify-dll", dll.name], root)
                if status == 0:
                    raise RuntimeError(f"DLL witness accepted a different symbol: {text}")
                status, text = run_command([allocation_probe, executable, "other", "witness-dll", "0"], root)
                if status:
                    raise RuntimeError(f"DLL witness allocation probe failed: {text}")
                allocation_result = tuple(map(int, text.split()))
                if allocation_result[0] != 1 or not allocation_result[2]:
                    raise RuntimeError(f"DLL witness allocation probe did not verify the image: {text}")
                for failure in range(1, allocation_result[2] + 1):
                    status, text = run_command(
                        [allocation_probe, executable, "other", "witness-dll", str(failure)], root)
                    if status or int(text.split()[0]) != 0:
                        raise RuntimeError(f"DLL witness allocation failure {failure} leaked: {text}")
        status, text = run_command([probe, dll, "other", "write-mixed", dll_witness], root)
        if status:
            raise RuntimeError(f"Could not write mixed provider witness: {text}")
        main.write_text(
            "extern int other(void); int foo(void) { return 5; } "
            "__attribute__((alias(\"foo\"))) int __vo4_probe_1(void); "
            "int main(void) { return other() != 42 || foo() != 5; }\n", encoding="utf-8")
        status, text = run_command(
            [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
             "-static", "-Wl,--dynamicbase", main, dll_witness, dll, "-o", executable], root, clang_env)
        if status:
            raise RuntimeError(f"Could not link mixed provider witness: {text}")
        status, text = run_command([probe, executable, "other", "verify-mixed", dll.name], root)
        if status:
            raise RuntimeError(f"Mixed DLL and static provider witness failed: {text}")
        mixed_image = bytearray(executable.read_bytes())
        mixed_record = mixed_image.find(bytes(range(32)))
        if mixed_record < 0:
            raise RuntimeError("Mixed provider witness marker was not found")
        mixed_image[mixed_record + 56] ^= 1
        mixed_bad = root / "mixed-witness-tampered.exe"
        mixed_bad.write_bytes(mixed_image)
        status, text = run_command([probe, mixed_bad, "other", "verify-mixed", dll.name], root)
        if status == 0:
            raise RuntimeError(f"Mixed witness accepted a changed static provider: {text}")
        status, text = run_command([executable], root)
        if status:
            raise RuntimeError(f"Mixed provider witness executable failed: {text}")
        for name, directive in (
            ("extra-option", " -export:other -defaultlib:unwanted.lib"),
            ("export-modifier", " -export:other,DATA"),
            ("export-alias", " -export:other=unexpected"),
            ("newline", " -export:other\\\\n -export:other"),
        ):
            source.write_text(
                '__asm__(".section .drectve,\\"yn\\"\\n.ascii \\"' + directive +
                '\\"\\n.text\\n"); int other(void) { return 1; }', encoding="utf-8")
            status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
            if status:
                raise RuntimeError(f"Could not compile COFF {name} directive fixture: {text}")
            status, text = run_command([probe, obj, "foo", "generated-dll", "other"], root)
            if status == 0:
                raise RuntimeError(f"Unsafe COFF {name} directive was accepted: {text}")
        for name, definition, expected in (
            ("uninitialized-data", "int value; int foo(void) { return ++value; }", True),
            ("directives", "__declspec(dllexport) int foo(void) { return 1; }", False),
        ):
            source.write_text(definition, encoding="utf-8")
            status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
            if status:
                raise RuntimeError(f"Could not compile COFF {name} fixture: {text}")
            path = root / f"real-coff-{name}.lib"
            path.write_bytes(coff_archive(obj=obj.read_bytes(), long_name=True))
            status, text = run_command([probe, path, "foo"], root)
            if (status == 0) != expected:
                raise RuntimeError(f"Real COFF {name} inspection failed: {text}")
            if expected:
                main, executable = root / "coff-main.c", root / "coff-main.exe"
                main.write_text("extern int foo(void); int main(void) { return foo() != 1; }", encoding="utf-8")
                status, text = run_command(
                    [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
                     "-static", main, path, "-o", executable], root, clang_env)
                if status:
                    raise RuntimeError(f"Could not link real COFF archive: {text}")
                status, text = run_command([executable], root)
                if status:
                    raise RuntimeError(f"Real COFF archive executable failed: {text}")

        source.write_text("__attribute__((weak)) int foo(void) { return 99; } "
                          "int force(void) { return 7; }", encoding="utf-8")
        status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
        if status:
            raise RuntimeError(f"Could not compile COFF weak alias fixture: {text}")
        path = root / "real-coff-weak-alias.a"
        path.write_bytes(archive(obj.read_bytes()))
        status, text = run_command([probe, path, "foo"], root)
        if status:
            raise RuntimeError(f"Clang COFF weak provider was not recognized: {text}")
        status, text = run_command([probe, path, "foo", "no-provider"], root)
        if status == 0:
            raise RuntimeError(f"Clang COFF weak alias was ignored as a provider: {text}")
        provider_probe = root / "coff-provider-probe.exe"
        status, text = run_command(
            [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
             "-static", "-std=c99", "-I", driver, "-o", provider_probe,
             FIXTURES / "windows_coff_provider_probe.c", driver / "host" / "windows" / "native_libraries.c",
             driver / "host" / "windows" / "native_snapshots.c", driver / "toolchain" / "tcc_windows.c",
             driver / "host" / "windows" / "clang_staging.c", driver / "toolchain" / "clang_windows.c",
             driver / "target" / "windows_x64.c",
             driver / "native" / "pe-x64" / "native_pe.c", driver / "native" / "archive" / "native_archive.c",
             driver / "native" / "elf64" / "native_elf_object.c",
             driver / "native" / "elf64" / "native_header_object.c",
             driver / "common" / "native_symbols.c", "-ladvapi32", "-lntdll"], root, clang_env)
        if status:
            raise RuntimeError(f"Could not build COFF provider accounting probe: {text}")
        toolchain_probe = root / "coff-toolchain-probe.exe"
        status, text = run_command(
            [tcc, "-std=c99", "-I", driver, "-o", toolchain_probe,
             FIXTURES / "windows_toolchain_probe.c", driver / "toolchain" / "tcc_windows.c",
             driver / "toolchain" / "clang_windows.c"], root)
        if status:
            raise RuntimeError(f"Could not build COFF toolchain probe: {text}")
        symbols = root / "coff-symbols.txt"
        symbols.write_bytes(b"foo 0 1\n")
        dll_symbols = root / "coff-dll-symbols.txt"
        dll_symbols.write_bytes(b"other 0 1\n")
        dll_provider_env = dict(os.environ, VO4_TEST_COFF_FIRST=str(dll),
                                VO4_TEST_COFF_SYMBOLS=str(dll_symbols))
        dll_provider_env.pop("VO4_TEST_COFF_SECOND", None)
        dll_provider_env.pop("VO4_TEST_COFF_STAGE", None)
        status, text = run_command([provider_probe], root, dll_provider_env)
        if status:
            raise RuntimeError(f"Clang DLL provider was not accepted: {text}")
        dll_provider_env["VO4_TEST_COFF_SECOND"] = str(isolated)
        status, text = run_command([provider_probe], root, dll_provider_env)
        if status == 0 or "multiple explicitly supplied native libraries provide 'other'" not in text:
            raise RuntimeError(f"Conflicting Clang DLL providers were not rejected: {text}")
        dll_stage_env = dict(dll_provider_env, VO4_TEST_COFF_STAGE="1", VO4_TEST_COFF_DLL="1",
                             VO4_TEST_COFF_VERIFY=str(executable),
                             VO4_TEST_COFF_REJECT=str(tampered), TEMP=str(root), TMP=str(root))
        dll_stage_env.pop("VO4_TEST_COFF_SECOND", None)
        dll_process = subprocess.Popen([str(provider_probe)], cwd=root, env=dll_stage_env,
                                       stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                       text=True, encoding="utf-8")
        dll_staged = None
        try:
            line = dll_process.stdout.readline().strip()
            if not line:
                raise RuntimeError("DLL witness snapshot was not staged")
            dll_staged = Path(line)
            if not dll_staged.is_file() or dll_staged.read_bytes() != dll.read_bytes():
                raise RuntimeError("Clang DLL snapshot differs from its source")
            try:
                with exclusive_file(dll_staged):
                    pass
            except OSError:
                pass
            else:
                raise RuntimeError("Clang DLL snapshot allowed exclusive modification")
            status, text = run_command([probe, dll, "other", "write-dll", dll_witness], root)
            if status:
                raise RuntimeError(f"Could not write staged DLL witness: {text}")
            main.write_text("extern int other(void); int main(void) { return other() != 42; }\n",
                            encoding="utf-8")
            status, text = run_command(
                [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
                 "-static", "-Wl,--dynamicbase", main, dll_witness, dll_staged, "-o", executable],
                root, clang_env)
            if status:
                raise RuntimeError(f"Could not link protected DLL witness snapshot: {text}")
            status, text = run_command([probe, executable, "other", "verify-dll", dll.name], root)
            if status:
                raise RuntimeError(f"Protected DLL witness snapshot verification failed: {text}")
        finally:
            _, errors = dll_process.communicate(input="\n", timeout=30)
            if dll_process.returncode:
                raise RuntimeError(f"DLL witness snapshot probe failed: {errors}")
        if dll_staged and dll_staged.parent.parent.exists():
            raise RuntimeError("DLL witness staging directory was not cleaned up")
        mixed_symbols = root / "coff-mixed-symbols.txt"
        mixed_symbols.write_bytes(b"other 0 1\nfoo 0 1\n")
        mixed_env = dict(dll_stage_env, VO4_TEST_COFF_MIXED="1", VO4_TEST_COFF_SECOND=str(path),
                         VO4_TEST_COFF_SYMBOLS=str(mixed_symbols))
        mixed_env.pop("VO4_TEST_COFF_REJECT", None)
        mixed_process = subprocess.Popen([str(provider_probe)], cwd=root, env=mixed_env,
                                         stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                         text=True, encoding="utf-8")
        mixed_staged = []
        try:
            for _ in range(2):
                line = mixed_process.stdout.readline().strip()
                if not line:
                    raise RuntimeError("Mixed provider witness snapshot was not staged")
                mixed_staged.append(Path(line))
            if not all(item.is_file() for item in mixed_staged):
                raise RuntimeError("Mixed provider witness snapshot is missing")
            status, text = run_command([probe, dll, "other", "write-mixed", dll_witness], root)
            if status:
                raise RuntimeError(f"Could not write mixed snapshot witness: {text}")
            main.write_text("extern int other(void), foo(void); "
                            "int main(void) { return other() != 42 || foo() != 99; }\n", encoding="utf-8")
            status, text = run_command(
                [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
                 "-static", "-Wl,--dynamicbase", main, dll_witness, *mixed_staged, "-o", executable],
                root, clang_env)
            if status:
                raise RuntimeError(f"Could not link mixed provider snapshots: {text}")
            status, text = run_command([probe, executable, "other", "verify-mixed", dll.name], root)
            if status:
                raise RuntimeError(f"Mixed provider snapshots failed verification: {text}")
            status, text = run_command([executable], root)
            if status:
                raise RuntimeError(f"Mixed provider snapshot executable failed: {text}")
        finally:
            _, errors = mixed_process.communicate(input="\n", timeout=30)
            if mixed_process.returncode:
                raise RuntimeError(f"Mixed provider snapshot probe failed: {errors}")
        if mixed_staged and mixed_staged[0].parent.parent.exists():
            raise RuntimeError("Mixed provider snapshot staging directory was not cleaned up")
        uncalled_symbols = root / "coff-uncalled-symbols.txt"
        uncalled_symbols.write_bytes(b"other 0 0\n")
        uncalled_env = dict(dll_stage_env, VO4_TEST_COFF_UNCALLED="1",
                            VO4_TEST_COFF_SYMBOLS=str(uncalled_symbols))
        uncalled_env.pop("VO4_TEST_COFF_REJECT", None)
        uncalled_process = subprocess.Popen([str(provider_probe)], cwd=root, env=uncalled_env,
                                            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                            text=True, encoding="utf-8")
        uncalled_staged = None
        try:
            line = uncalled_process.stdout.readline().strip()
            if not line:
                raise RuntimeError("Uncalled DLL snapshot was not staged")
            uncalled_staged = Path(line)
            main.write_text("int main(void) { return 0; }\n", encoding="utf-8")
            status, text = run_command(
                [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
                 "-static", main, "-o", executable], root, clang_env)
            if status:
                raise RuntimeError(f"Could not link uncalled provider fixture: {text}")
        finally:
            _, errors = uncalled_process.communicate(input="\n", timeout=30)
            if uncalled_process.returncode:
                raise RuntimeError(f"Uncalled provider snapshot probe failed: {errors}")
        if uncalled_staged and uncalled_staged.parent.parent.exists():
            raise RuntimeError("Uncalled provider snapshot staging directory was not cleaned up")
        provider_env = dict(os.environ)
        provider_env.update(VO4_TEST_COFF_FIRST=str(path), VO4_TEST_COFF_SYMBOLS=str(symbols))
        provider_env.pop("VO4_TEST_COFF_SECOND", None)
        provider_env.pop("VO4_TEST_COFF_DLL", None)
        status, text = run_command([provider_probe], root, provider_env)
        if status:
            raise RuntimeError(f"Single weak COFF provider was not accepted: {text}")
        provider_env["VO4_TEST_COFF_SECOND"] = str(root / "real-coff-uninitialized-data.lib")
        status, text = run_command([provider_probe], root, provider_env)
        if status == 0 or "multiple explicitly supplied native libraries provide 'foo'" not in text:
            raise RuntimeError(f"Conflicting weak COFF provider was not rejected: {text}")
        stage_env = dict(provider_env)
        stage_env.pop("VO4_TEST_COFF_SECOND", None)
        stage_env.update(VO4_TEST_COFF_STAGE="1", VO4_TEST_COFF_VERIFY=str(root / "staged.exe"),
                         TEMP=str(root), TMP=str(root))
        staged = None
        process = subprocess.Popen([str(provider_probe)], cwd=root, env=stage_env,
                                   stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                   text=True, encoding="utf-8")
        try:
            line = process.stdout.readline().strip()
            if not line:
                raise RuntimeError("COFF witness snapshot was not staged")
            staged = Path(line)
            if not staged.is_file():
                raise RuntimeError(f"COFF witness snapshot does not exist: {staged}")
            staged_archive = staged.parent / "library.a"
            original = path.read_bytes()
            if staged_archive.read_bytes() != original:
                raise RuntimeError("Clang native snapshot differs from its source")
            for protected in (staged, staged_archive):
                try:
                    with exclusive_file(protected):
                        pass
                except OSError:
                    pass
                else:
                    raise RuntimeError(f"Clang native snapshot allowed exclusive modification: {protected}")
            try:
                path.write_bytes(b"changed after snapshot")
                if staged_archive.read_bytes() != original:
                    raise RuntimeError("Clang native snapshot changed with its source")
            finally:
                path.write_bytes(original)
            staged_main, staged_asm, staged_exe = root / "staged-main.c", root / "staged.s", root / "staged.exe"
            staged_object = root / "staged-object.tmp"
            staged_main.write_text("extern int foo(void); int main(void) { return foo() != 99; }",
                                   encoding="utf-8")
            status, text = run_command([probe, obj, "foo", "write-assembly", staged_asm], root)
            if status:
                raise RuntimeError(f"Could not write staged COFF witness: {text}")
            status, text = run_command(
                [clang, *flags, "-c", "-x", "c", staged_main, "-o", staged_object], root, clang_env)
            if status:
                raise RuntimeError(f"Could not compile staged COFF generated object: {text}")
            native_env = dict(clang_env)
            native_env.update(VO4_TEST_CLANG=str(clang), VO4_TEST_LINKER=str(clang.parent / "ld.lld.exe"),
                              VO4_TEST_SYSROOT=str(sysroot), VO4_TEST_OBJECT=str(staged_object),
                              VO4_TEST_WITNESS=str(staged_asm), VO4_TEST_ARCHIVE=str(staged),
                              VO4_TEST_EXECUTABLE=str(staged_exe))
            status, text = run_command([toolchain_probe, "--native-link"], root, native_env)
            if status:
                raise RuntimeError(f"Could not link protected COFF witness snapshot: {text}")
            status, text = run_command([probe, staged_exe, "1", "verify-pe"], root)
            if status:
                raise RuntimeError(f"Protected COFF witness snapshot verification failed: {text}")
            status, text = run_command([staged_exe], root)
            if status:
                raise RuntimeError(f"Protected COFF witness snapshot execution failed: {text}")
        finally:
            _, errors = process.communicate(input="\n", timeout=30)
            if process.returncode:
                raise RuntimeError(f"COFF witness snapshot probe failed: {errors}")
        if staged and staged.parent.parent.exists():
            raise RuntimeError("COFF witness staging directory was not cleaned up")
        source.write_text("void bar(void) {}", encoding="utf-8")
        status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
        if status:
            raise RuntimeError(f"Could not compile failing staged COFF provider: {text}")
        bad_object = bytearray(obj.read_bytes())
        sections = struct.unpack_from("<H", bad_object, 2)[0]
        text_section = next((20 + i * 40 for i in range(sections)
                             if bad_object[20 + i * 40:28 + i * 40].rstrip(b"\0") == b".text"), None)
        if text_section is None:
            raise RuntimeError("Failing staged COFF provider has no text section")
        struct.pack_into("<I", bad_object, text_section + 36,
                         struct.unpack_from("<I", bad_object, text_section + 36)[0] | 0x1000)
        staged_first, staged_bad, staged_symbols = root / "staged-first.a", root / "staged-bad.a", root / "staged-symbols"
        staged_first.write_bytes(indexed_archive([(first_object, [b"foo"])]))
        staged_bad.write_bytes(indexed_archive([(bytes(bad_object), [b"bar"])]))
        staged_symbols.write_bytes(b"foo 0 1\nbar 0 1\n")
        fail_env = dict(stage_env)
        fail_env.update(VO4_TEST_COFF_FIRST=str(staged_first), VO4_TEST_COFF_SECOND=str(staged_bad),
                        VO4_TEST_COFF_SYMBOLS=str(staged_symbols))
        before = set(root.glob("vo4-*"))
        result = subprocess.run([str(provider_probe)], cwd=root, env=fail_env, stdin=subprocess.DEVNULL,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, encoding="utf-8", timeout=30)
        if result.returncode == 0 or "could not prepare Clang native provider witnesses" not in result.stderr:
            raise RuntimeError(f"Invalid staged COFF provider was not rejected: {result.stderr}")
        if set(root.glob("vo4-*")) != before:
            raise RuntimeError("Failed COFF witness staging leaked temporary files")
        main, executable = root / "coff-weak-main.c", root / "coff-weak-main.exe"
        main.write_text("extern int foo(void); int main(void) { return foo() != 99; }", encoding="utf-8")
        status, text = run_command(
            [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
             "-static", main, path, "-o", executable], root, clang_env)
        if status:
            raise RuntimeError(f"Could not link Clang COFF weak provider: {text}")
        status, text = run_command([executable], root)
        if status:
            raise RuntimeError(f"Clang COFF weak provider execution failed: {text}")


def rva_offset(data, pe, rva):
    count = struct.unpack_from("<H", data, pe + 6)[0]
    section = pe + 24 + struct.unpack_from("<H", data, pe + 20)[0]
    for index in range(count):
        base = section + 40 * index
        address, size = struct.unpack_from("<II", data, base + 12)
        if address <= rva < address + size:
            return struct.unpack_from("<I", data, base + 20)[0] + rva - address
    raise RuntimeError(f"RVA not found in fixture: {rva}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--tcc", type=Path, required=True)
    parser.add_argument("--clang", type=Path)
    parser.add_argument("--sysroot", type=Path)
    args = parser.parse_args()
    if bool(args.clang) != bool(args.sysroot):
        parser.error("--clang and --sysroot must be supplied together")
    if args.clang and os.name != "nt":
        parser.error("--clang COFF archive tests require Windows")
    compiler, tcc = args.compiler.resolve(), args.tcc.resolve()
    with tempfile.TemporaryDirectory(prefix="native-library-tests-") as directory:
        root = Path(directory)
        libs = root / "libs \u5934"
        libs.mkdir()
        source, output, exe = root / "program.vo4", root / "program.c", root / "program.exe"
        header, provider, obj = root / "api.h", root / "provider.c", root / "provider.o"
        archive, dll, marker = root / "provider.a", root / "provider.dll", root / "loaded-marker"
        unicode_dll = libs / "provider.dll"
        emit = ["--emit-c", "--c-header", header, source, output]
        add_source = 'extern "C" int64 add(int64 v_a, int64 v_b); void main() { unsafe { print(add(1, 2)); } }'
        add_header = "#include <stdint.h>\nint64_t add(int64_t, int64_t);"
        driver = FIXTURES.parent.parent / "compiler" / "src" / "driver"
        for name, sources in (
            ("archive-boundary", (FIXTURES / "native_archive_boundary_probe.c",
                                  driver / "native" / "archive" / "native_archive.c")),
            ("pe-boundary", (FIXTURES / "native_pe_boundary_probe.c",
                             driver / "native" / "pe-x64" / "native_pe.c",
                             driver / "common" / "native_symbols.c")),
        ):
            probe = root / (name + ".exe")
            status, text = run_command([tcc, "-std=c99", "-I", driver, "-o", probe, *sources], root)
            if status:
                raise RuntimeError(f"Could not build {name} probe: {text}")
            status, text = run_command([probe], root)
            if status:
                raise RuntimeError(f"{name} probe failed: {text}")
        if os.name == "nt":
            test_coff_archives(compiler, tcc, root, driver, args.clang.resolve() if args.clang else None,
                               args.sysroot.resolve() if args.sysroot else None)

        def write(path, text):
            path.write_text(text, encoding="utf-8")

        def run(executable, arguments=(), env=None):
            return run_command([executable, *arguments], root, env)

        def require(executable, arguments=(), expected=None, env=None):
            status, text = run(executable, arguments, env)
            if status or (expected is not None and text != expected):
                raise RuntimeError(f"{executable} failed ({status}): {text}")
            return text

        def tcc_run(*arguments):
            require(tcc, arguments)

        def reject(arguments, expected):
            write(output, "preserved")
            status, text = run(compiler, arguments)
            if status == 0 or expected not in text or output.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError(f"Expected native provider failure {expected!r}: {text}")

        def reject_executable(arguments, expected=None):
            status, text = run(compiler, arguments)
            if (status == 0 or (expected is not None and expected not in text)
                    or exe.read_text(encoding="utf-8") != "previous executable"):
                raise RuntimeError(f"Executable failure did not preserve the previous output: {text}")

        write(source, add_source)
        write(header, add_header)
        escaped_marker = str(marker).replace("\\", "\\\\")
        write(provider, "#include <stdint.h>\n#include <windows.h>\n"
              "__declspec(dllexport) int64_t add(int64_t a, int64_t b) { return a + b; }\n"
              "BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r) { if (reason == DLL_PROCESS_ATTACH) { "
              f'HANDLE f = CreateFileA("{escaped_marker}", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); '
              "if (f != INVALID_HANDLE_VALUE) CloseHandle(f); } return 1; }")
        tcc_run("-std=c99", "-c", "-o", obj, provider)
        tcc_run("-ar", "rcs", archive, obj)
        tcc_run("-shared", "-o", dll, provider)
        loader_source, loader = root / "loader.c", root / "loader.exe"
        escaped_dll = str(dll).replace("\\", "\\\\")
        write(loader_source, f'#include <windows.h>\nint main(void) {{ HMODULE h = LoadLibraryA("{escaped_dll}"); '
              "if (!h) return 1; FreeLibrary(h); return 0; }")
        tcc_run("-o", loader, loader_source)
        require(loader)
        if not marker.exists():
            raise RuntimeError("DLL load detector did not fire")
        marker.unlink()
        shutil.copyfile(dll, unicode_dll)
        require(compiler, [*emit, "--native-lib", unicode_dll])
        if marker.exists():
            raise RuntimeError("DLL provider inspection loaded the DLL")
        dll.unlink()
        require(compiler, ["--c-header", header, "--native-lib", unicode_dll, source])
        if marker.exists() or dll.exists():
            raise RuntimeError("DLL executable build loaded or copied the DLL")
        shutil.copyfile(unicode_dll, dll)
        require(exe, expected="3")
        if not marker.exists():
            raise RuntimeError("DLL executable did not load the provider")
        marker.unlink()
        require(compiler, [*emit, "--native-lib", archive, "--native-lib", archive])
        hard_link = root / "alias.a"
        os.link(archive, hard_link)
        require(compiler, [*emit, "--native-lib", archive, "--native-lib", hard_link])
        require(compiler, ["--c-header", header, "--native-lib", archive, "--native-lib", hard_link, source])
        require(exe, expected="3")
        reject([*emit, "--native-lib", archive, "--native-lib", dll], "multiple explicitly supplied native libraries provide")
        reject(["--c-header", header, source], "no explicitly supplied native library provides 'add'")
        reject([*emit, "--native-lib", root / "missing.a"], "could not open native library")
        reject([*emit, "--native-lib", provider], "malformed, unsupported, or incompatible")
        renamed, deployed = libs / "renamed.dll", root / "renamed.dll"
        shutil.copyfile(dll, renamed)
        require(compiler, ["--c-header", header, "--native-lib", renamed, source])
        if deployed.exists() or marker.exists():
            raise RuntimeError("Renamed DLL build loaded or copied the DLL")
        shutil.copyfile(renamed, deployed)
        require(exe, expected="3")
        if not marker.exists():
            raise RuntimeError("Renamed DLL import did not load the provider")
        marker.unlink()
        extensionless = libs / "native"
        shutil.copyfile(dll, extensionless)
        write(exe, "previous executable")
        reject_executable(["--c-header", header, "--native-lib", extensionless, source], "must have a filename extension")
        reject_executable(["--c-header", header, "--native-lib", unicode_dll, "--native-lib", dll, source], "same DLL name")

        probe_dir = root / "link-probe"
        probe_lib = probe_dir / "tcc" / "lib"
        probe_lib.mkdir(parents=True)
        probe_compiler, probe_tcc = probe_dir / "vo4c.exe", probe_dir / "tcc" / "tcc.exe"
        probe_library, probe_marker = probe_dir / "snapshot.a", probe_dir / "marker"
        shutil.copyfile(compiler, probe_compiler)
        for name in ("crt1.o", "libtcc1.a", "msvcrt.def", "kernel32.def"):
            shutil.copyfile(tcc.parent / "lib" / name, probe_lib / name)
        tcc_run("-o", probe_tcc, FIXTURES / "native_link_backend_probe.c", "-lshell32")
        shutil.copyfile(archive, probe_library)
        with junction(probe_dir / "llvm", compiler.parent / "llvm"), \
             junction(probe_dir / "mingw", compiler.parent / "mingw"):
            env = os.environ.copy()
            env.update(VO4_NATIVE_TEST_BACKEND=str(tcc), VO4_NATIVE_TEST_LIBRARY=str(probe_library),
                       VO4_NATIVE_TEST_MARKER=str(probe_marker))
            scratch = root / "runtime-failure-temp"
            scratch.mkdir()
            failure_env = dict(env, TMP=str(scratch), TEMP=str(scratch))
            for name in ("crt1.o", "msvcrt.def", "kernel32.def", "libtcc1.a"):
                runtime = probe_lib / name
                held = probe_lib / (name + ".held")
                runtime.rename(held)
                try:
                    write(exe, "previous executable")
                    status, text = run(probe_compiler, ["--c-header", header, "--native-lib", archive, source],
                                       env=failure_env)
                    if (status == 0 or "could not prepare bundled TCC runtime" not in text or
                            exe.read_text(encoding="utf-8") != "previous executable"):
                        raise RuntimeError(f"Missing runtime {name} did not preserve the executable: {text}")
                    if list(scratch.iterdir()):
                        raise RuntimeError(f"Missing runtime {name} left temporary files: {list(scratch.iterdir())}")
                finally:
                    held.rename(runtime)
            require(probe_compiler, ["--c-header", header, "--native-lib", probe_library, source], env=env)
            if not probe_marker.exists() or probe_marker.read_text(encoding="utf-8") != "locked" or probe_library.read_bytes() != b"changed":
                raise RuntimeError("Native snapshot was not protected during linking")
        require(exe, expected="3")
        if marker.exists():
            raise RuntimeError("Archive-backed executable unexpectedly loaded the DLL")
        unicode_source = libs / "unicode app.vo4"
        shutil.copyfile(source, unicode_source)
        require(compiler, ["--c-header", header, "--native-lib", archive, unicode_source])
        require(libs / "unicode app.exe", expected="3")

        first, second = root / "first.a", root / "second.a"
        write(provider, "#include <stdint.h>\nextern int64_t helper(void); int64_t add(int64_t a, int64_t b) { return a + b + helper(); }")
        tcc_run("-c", "-o", obj, provider)
        tcc_run("-ar", "rcs", first, obj)
        write(provider, "#include <stdint.h>\nint64_t helper(void) { return 4; }")
        tcc_run("-c", "-o", obj, provider)
        tcc_run("-ar", "rcs", second, obj)
        require(compiler, ["--c-header", header, "--native-lib", first, "--native-lib", second, source])
        require(exe, expected="7")
        write(exe, "previous executable")
        reject_executable(["--c-header", header, "--native-lib", first, source])
        with exclusive_file(exe):
            status, text = run(compiler, ["--c-header", header, "--native-lib", archive, source])
            if status == 0 or "could not save executable" not in text:
                raise RuntimeError(f"Locked executable was unexpectedly replaced: {text}")
        if exe.read_text(encoding="utf-8") != "previous executable":
            raise RuntimeError("Failed executable replacement changed the existing executable")
        weak = root / "weak.a"
        write(provider, "#include <stdint.h>\n__attribute__((weak)) int64_t add(int64_t a, int64_t b) { return a + b; }")
        tcc_run("-c", "-o", obj, provider)
        tcc_run("-ar", "rcs", weak, obj)
        require(compiler, [*emit, "--native-lib", weak])

        modules = [root / name for name in ("app", "a", "b")]
        for folder in modules:
            folder.mkdir()
        module_files = [folder / "main.vo4" for folder in modules]
        write(module_files[0], "module app; import a; import b; void main() { print(a.value() + b.value()); }")
        write(module_files[1], 'module a; extern "C" int64 add(int64 v_x, int64 v_y); public int64 value() { unsafe { return add(1, 2); } }')
        write(module_files[2], 'module b; extern "C" int64 add(int64 v_a, int64 v_b); public int64 value() { unsafe { return add(3, 4); } }')
        require(compiler, ["--emit-c", "--c-header", header, "--native-lib", archive, module_files[0], output])
        require(compiler, ["--c-header", header, "--native-lib", archive, module_files[0]])
        require(modules[0] / "main.exe", expected="10")
        shutil.copyfile(dll, modules[0] / "provider.dll")
        require(compiler, ["--c-header", header, "--native-lib", dll, module_files[0]])
        if marker.exists():
            raise RuntimeError("Module DLL executable loaded provider during link")
        require(modules[0] / "main.exe", expected="10")
        if not marker.exists():
            raise RuntimeError("Module DLL executable did not load provider")
        marker.unlink()

        write(header, "double cos(double);")
        write(source, 'extern "C" float64 cos(float64 v_x); void main() { unsafe { print(cos(0.0)); } }')
        reject([*emit, "--native-lib", archive], "no explicitly supplied native library provides 'cos'")
        collision_dll, collision_archive = root / "collision.dll", root / "collision.a"
        write(provider, "__declspec(dllexport) double cos(double x) { return 123.0; }")
        tcc_run("-shared", "-o", collision_dll, provider)
        write(provider, "__attribute__((weak)) double cos(double x) { return 123.0; }")
        tcc_run("-c", "-o", obj, provider)
        tcc_run("-ar", "rcs", collision_archive, obj)
        for library in (collision_dll, collision_archive):
            require(compiler, [*emit, "--native-lib", library])
            write(exe, "previous executable")
            require(compiler, ["--c-header", header, "--native-lib", library, source])
            require(exe, expected="123")
        write(header, "#include <stdint.h>\nint64_t _start(void);")
        write(source, 'extern "C" int64 _start(); void main() { unsafe { print(_start()); } }')
        write(provider, "#include <stdint.h>\n__attribute__((weak)) int64_t _start(void) { return 123; }")
        runtime = root / "runtime-collision.a"
        tcc_run("-c", "-o", obj, provider)
        tcc_run("-ar", "rcs", runtime, obj)
        write(exe, "previous executable")
        reject_executable(["--c-header", header, "--native-lib", runtime, source], "conflicts with the bundled TCC runtime")
        write(header, add_header)
        write(source, "void main() {}")
        require(compiler, ["--c-header", header, "--native-lib", archive, source])
        write(source, add_source)
        data_dll, data_archive = root / "data.dll", root / "data.a"
        write(provider, "#include <stdint.h>\n__declspec(dllexport) int64_t add = 1;")
        tcc_run("-shared", "-o", data_dll, provider)
        tcc_run("-c", "-o", obj, provider)
        tcc_run("-ar", "rcs", data_archive, obj)
        for library in (data_dll, data_archive):
            reject([*emit, "--native-lib", library], "native symbol 'add' is not a function")
        write(provider, "#include <stdint.h>\nstatic int64_t add(int64_t a, int64_t b) { return a + b; } int another(void) { return 1; }")
        tcc_run("-c", "-o", obj, provider)
        missing = root / "missing.a"
        tcc_run("-ar", "rcs", missing, obj)
        reject([*emit, "--native-lib", missing], "no explicitly supplied native library provides 'add'")

        dll_bytes = bytearray(dll.read_bytes())
        pe = struct.unpack_from("<I", dll_bytes, 60)[0]
        dll_bytes[pe + 4:pe + 6] = b"\x4c\x01"
        wrong_arch = root / "wrong-arch.dll"
        wrong_arch.write_bytes(dll_bytes)
        reject([*emit, "--native-lib", wrong_arch], "malformed, unsupported, or incompatible")
        dll_bytes = bytearray(dll.read_bytes())
        export_rva = struct.unpack_from("<I", dll_bytes, pe + 24 + 112)[0]
        export = rva_offset(dll_bytes, pe, export_rva)
        function_rva = struct.unpack_from("<I", dll_bytes, export + 28)[0]
        function = rva_offset(dll_bytes, pe, function_rva)
        struct.pack_into("<I", dll_bytes, function, export_rva)
        forward = root / "forward.dll"
        forward.write_bytes(dll_bytes)
        reject([*emit, "--native-lib", forward], "forwarded DLL export")

        archive_bytes = bytearray(archive.read_bytes())
        index_size = int(archive_bytes[56:66].decode("ascii").strip())
        next_member = 68 + index_size + index_size % 2
        long_name = b"a_long_native_object_filename.o/\n"
        long_header = (f'{"//":<16}{0:<12}{0:<6}{0:<6}{"100644":<8}{len(long_name):<10}`\n').encode("ascii")
        extra = long_header + long_name + (b"\n" if len(long_name) % 2 else b"")
        long_bytes = archive_bytes[:next_member] + extra + archive_bytes[next_member:]
        index_entries = struct.unpack_from(">I", long_bytes, 68)[0]
        for index in range(index_entries):
            position = 72 + 4 * index
            struct.pack_into(">I", long_bytes, position, struct.unpack_from(">I", long_bytes, position)[0] + len(extra))
        long_bytes[next_member + len(extra):next_member + len(extra) + 16] = b"/0".ljust(16, b" ")
        long_archive = root / "long.a"
        long_archive.write_bytes(long_bytes)
        require(compiler, [*emit, "--native-lib", long_archive])
        tcc_run("-o", exe, output, long_archive)
        require(exe, expected="3")
        long_bytes[next_member + len(extra) + 1] = ord("9")
        bad_long = root / "bad-long.a"
        bad_long.write_bytes(long_bytes)
        reject([*emit, "--native-lib", bad_long], "malformed, unsupported, or incompatible")
        wrong_object = archive_bytes[:]
        wrong_object[next_member + 60 + 18:next_member + 60 + 20] = b"\x03\x00"
        wrong_archive = root / "wrong-arch.a"
        wrong_archive.write_bytes(wrong_object)
        reject([*emit, "--native-lib", wrong_archive], "malformed, unsupported, or incompatible")
        unindexed = root / "unindexed.a"
        unindexed.write_bytes(archive_bytes[:8] + archive_bytes[next_member:])
        reject([*emit, "--native-lib", unindexed], "malformed, unsupported, or incompatible")
        archive_bytes[72:76] = b"\x00\x00\x00\x01"
        broken = root / "broken.a"
        broken.write_bytes(archive_bytes)
        reject([*emit, "--native-lib", broken], "malformed, unsupported, or incompatible")
        if marker.exists():
            raise RuntimeError("A native DLL ran during validation")
        print("PASS native library provider validation", flush=True)


if __name__ == "__main__":
    main()
