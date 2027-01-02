#!/usr/bin/env python3
"""Verify native resource ownership, cleanup, and rejection diagnostics."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import re
import tempfile

from tests.support.test_support import build_windows_coff_archive, build_windows_executable, find_archiver, run_command
from tests.interop.providers.native_struct_c_integer_tests import ALIASES


FIXTURES = TESTS
SCALARS = [
    ("int8", "int8_t"), ("int16", "int16_t"), ("int32", "int32_t"),
    ("int64", "int64_t"), ("uint8", "uint8_t"), ("uint16", "uint16_t"),
    ("uint32", "uint32_t"), ("uint64", "uint64_t"), ("float32", "float"),
    ("float64", "double"), ("bool", "_Bool"), ("char4", "uint32_t"),
] + [(vo, c) for vo, c, *_ in ALIASES]

TYPED_DECL = "".join(
    f'extern "C" c_owned {vo} open_{vo}(c_int modeValue); '
    f'extern "C" void close_{vo}(c_inout {vo} p);\n'
    for vo, _ in SCALARS)
TYPED_DECL += '''
extern "C" const c_owned c_char open_const(c_int modeValue);
extern "C" void close_const(c_in c_char p);
extern "C" c_owned c_char open_bad(c_inout char4 chValue);
extern "C" c_owned c_char open_bad_nullable(c_inout char4? chValue);
extern "C" void close_nullable(c_inout c_char? p);
extern "C" c_borrow c_char borrowed_char();
extern "C" c_int set_int(c_inout c_int p, c_int valueData);
extern "C" c_int typed_first(c_in c_int aValue, c_inout c_int? bValue, c_int valueData);
extern "C" c_int typed_last(c_int valueData, c_inout c_int aValue, c_in c_int? bValue);
extern "C" c_int read_char(c_in c_char p);
extern "C" void use_void_last(nativeresource p, c_int valueData);
extern "C" c_owned c_int copy_int(c_in c_int p);
extern "C" c_int observe(cstring textValue2, c_in c_int p);
extern "C" void write_char4(c_inout char4 p, c_int badValue);
extern "C" void alias_char4(c_in char4 aValue, c_inout char4? bValue, c_int badValue);
extern "C" c_owned char4 open_invalid_char4();
'''
TYPED_DECL += "".join(
    f'extern "C" c_int exercise_{vo}(c_in {vo} aValue, c_inout {vo} bValue);\n'
    for vo, _ in SCALARS if vo != "char4")
TYPED_DECL += 'extern "C" void read_char4(c_in char4 p);\n'
STRUCT_DECL = '''
extern "C" struct Leaf { char4 chValue as "ch"; c_intmax_t signedValue as "s"; c_uintmax_t unsignedValue as "u"; cstring textValue2 as "text"; NativePtr pointerValue as "pointer"; }
extern "C" struct Record { Leaf leaf as "leaf"; }
extern "C" struct Other { Leaf leaf as "leaf"; }
extern "C" c_owned Record open_record(c_int modeValue);
extern "C" const c_owned Record open_const_record(c_int modeValue);
extern "C" void close_record(c_inout Record p);
extern "C" void close_const_record(c_in Record p);
extern "C" void close_other(c_inout Other p);
extern "C" c_int use_record(c_in Record aValue, c_inout Record bValue, c_int badValue);
extern "C" c_owned Record copy_record_bad(c_inout Record p);
extern "C" c_borrow c_int borrow_record(c_inout Record p, c_int badValue);
extern "C" c_int read_record(c_in Record p);
'''
STRUCT_HEADER = '''
struct Leaf { uint32_t ch; intmax_t s; uintmax_t u; const char *text; void *pointer; };
struct Record { struct Leaf leaf; };
struct Other { struct Leaf leaf; };
struct Record *open_record(int); const struct Record *open_const_record(int);
void close_record(struct Record *); void close_const_record(const struct Record *);
void close_other(struct Other *);
int use_record(const struct Record *, struct Record *, int);
struct Record *copy_record_bad(struct Record *);
int *borrow_record(struct Record *, int); int read_record(const struct Record *);
'''
STRUCT_PROVIDER = '''
struct Record *open_record(int mode) {
    if (!mode) { mark('N'); return NULL; }
    struct Record *p = malloc(sizeof(*p)); if (!p) abort();
    int slot = 0; while (slot < 64 && live[slot]) ++slot;
    if (slot == 64) abort(); live[slot] = p; mark('O');
    p->leaf.ch = mode == 2 ? 0xd800 : 65;
    p->leaf.s = 1; p->leaf.u = 2;
    p->leaf.text = (const char *)(uintptr_t)1; p->leaf.pointer = (void *)(uintptr_t)1;
    return p;
}
const struct Record *open_const_record(int mode) { return open_record(mode); }
void close_record(struct Record *p) { native_close(p); }
void close_const_record(const struct Record *p) { native_close((void *)p); }
void close_other(struct Other *p) { native_close(p); }
int use_record(const struct Record *a, struct Record *b, int bad) {
    if (a != b || a->leaf.ch != 65 || a->leaf.text != (const char *)(uintptr_t)1 ||
        a->leaf.pointer != (void *)(uintptr_t)1) abort();
    b->leaf.ch = bad ? 0xd800 : 66; mark('U'); return a->leaf.ch;
}
struct Record *copy_record_bad(struct Record *p) {
    struct Record *result = open_record(1); p->leaf.ch = 0xd800; return result;
}
int *borrow_record(struct Record *p, int bad) {
    static int value = 42; p->leaf.ch = bad ? 0x110000 : 65; mark('U'); return &value;
}
int read_record(const struct Record *p) { mark('U'); return p->leaf.ch; }
'''
ALIAS_DECL = '''
extern "C" c_owned Record alias_record(c_in Record aValue, c_inout Record bValue, c_in Record again, c_int modeValue);
extern "C" const c_owned Record alias_const_record(c_in Record aValue, c_in Record bValue, c_int modeValue);
extern "C" c_owned c_int alias_int(c_in c_int aValue, c_inout c_int bValue, c_in c_int again, c_int modeValue);
extern "C" const c_owned c_int alias_const_int(c_in c_int aValue, c_in c_int bValue, c_int modeValue);
extern "C" const c_owned c_int open_const_int(c_int modeValue);
extern "C" void close_const_int(c_in c_int p);
extern "C" NativePtr alias_void(nativeresource aValue, nativeresource bValue, nativeresource again, c_int modeValue);
extern "C" c_owned Record alias_mixed(c_in Record aValue, nativeresource bValue, c_int modeValue);
extern "C" c_owned Record reuse_record_bad(c_inout Record original);
'''
ALIAS_HEADER = '''
struct Record *alias_record(const struct Record *, struct Record *, const struct Record *, int);
const struct Record *alias_const_record(const struct Record *, const struct Record *, int);
int *alias_int(const int *, int *, const int *, int);
const int *alias_const_int(const int *, const int *, int);
const int *open_const_int(int);
void close_const_int(const int *);
void *alias_void(void *, void *, void *, int);
struct Record *alias_mixed(const struct Record *, void *, int);
struct Record *reuse_record_bad(struct Record *);
'''
ALIAS_PROVIDER = '''
struct Record *alias_record(const struct Record *a, struct Record *b, const struct Record *again, int mode) {
    if (a != again) abort(); mark('U');
    if (!mode) { mark('N'); return NULL; }
    if (mode == 1) return open_record(1);
    if (mode == 4) b->leaf.ch = 0xd800;
    return mode == 2 ? (struct Record *)a : b;
}
const struct Record *alias_const_record(const struct Record *a, const struct Record *b, int mode) {
    return alias_record(a, (struct Record *)b, a, mode);
}
int *alias_int(const int *a, int *b, const int *again, int mode) {
    if (a != again) abort(); mark('U');
    if (!mode) { mark('N'); return NULL; }
    if (mode == 1) return typed_open(1);
    return mode == 2 ? (int *)a : b;
}
const int *alias_const_int(const int *a, const int *b, int mode) {
    return alias_int(a, (int *)b, a, mode);
}
void close_const_int(const int *p) { native_close((void *)p); }
const int *open_const_int(int mode) { return typed_open(mode); }
void *alias_void(void *a, void *b, void *again, int mode) {
    return alias_int(a, b, again, mode);
}
struct Record *alias_mixed(const struct Record *a, void *b, int mode) {
    return alias_record(a, b, a, mode);
}
struct Record *reuse_record_bad(struct Record *original) {
    original->leaf.ch = 0xd800; return original;
}
'''
TYPED_HEADER = "\n#include <stddef.h>\n" + "".join(
    f"{c} *open_{vo}(int); void close_{vo}({c} *);\n" for vo, c in SCALARS)
TYPED_HEADER += ("const char *open_const(int); void close_const(const char *);\n"
                 "char *open_bad(uint32_t *); char *open_bad_nullable(uint32_t *);\n"
                 "void close_nullable(char *); char *borrowed_char(void);\n"
                 "int set_int(int *, int); int typed_first(const int *, int *, int);\n"
                 "int typed_last(int, int *, const int *); int read_char(const char *);\n"
                 "void use_void_last(void *, int); int *copy_int(const int *);\n"
                 "int observe(const char *, const int *); void write_char4(uint32_t *, int);\n"
                 "void alias_char4(const uint32_t *, uint32_t *, int);\n"
                 "uint32_t *open_invalid_char4(void);\n")
TYPED_HEADER += "".join(f"int exercise_{vo}(const {c} *, {c} *);\n"
                        for vo, c in SCALARS if vo != "char4")
TYPED_HEADER += "void read_char4(const uint32_t *);\n"
TYPED_PROVIDER = r'''
#include <stddef.h>
static void *typed_open(int mode) {
    if (!mode) { mark('N'); return NULL; }
    void *p = malloc(16); if (!p) abort();
    int slot = 0; while (slot < 64 && live[slot]) ++slot;
    if (slot == 64) abort();
    live[slot] = p; mark('O');
    ((char *)p)[0] = 'h'; ((char *)p)[1] = 'i'; ((char *)p)[2] = 0;
    return p;
}
''' + "".join(
    f"{c} *open_{vo}(int mode) {{ "
    + ("uint32_t *p = typed_open(mode); if (p) *p = 65; return p;" if vo == "char4" else "return typed_open(mode);")
    + "} "
    f"void close_{vo}({c} *p) {{ {'mark(65); ' if vo == 'c_char' else ''}native_close(p); }}\n"
    for vo, c in SCALARS)
TYPED_PROVIDER += '''
const char *open_const(int mode) { return typed_open(mode); }
void close_const(const char *p) { mark('B'); native_close((void *)p); }
char *open_bad(uint32_t *p) { char *result = typed_open(1); *p = 0xd800; return result; }
char *open_bad_nullable(uint32_t *p) { return open_bad(p); }
void close_nullable(char *p) { mark('A'); native_close(p); }
char *borrowed_char(void) { static char value; return &value; }
int set_int(int *p, int value) { *p = value; mark('U'); return value; }
int typed_first(const int *a, int *b, int value) {
    if (a != b || *a != value) abort(); *b += 1; mark('U'); return *a;
}
int typed_last(int value, int *a, const int *b) {
    if (a != b || *b != value) abort(); *a += 1; mark('U'); return *b;
}
int read_char(const char *p) { mark('U'); return *p; }
void use_void_last(void *p, int value) { (void)p; (void)value; abort(); }
int *copy_int(const int *p) { int *copy = typed_open(1); *copy = *p; return copy; }
int observe(const char *text, const int *p) { if (!text || *p != 21) abort(); mark('U'); return *p; }
void write_char4(uint32_t *p, int bad) { *p = bad ? 0xd800 : 65; mark('U'); }
void alias_char4(const uint32_t *a, uint32_t *b, int bad) {
    if (a != b || *a != 65) abort(); *b = bad ? 0xd800 : 66; mark('U');
}
uint32_t *open_invalid_char4(void) { uint32_t *p = typed_open(1); *p = 0xd800; return p; }
'''
TYPED_PROVIDER += "".join(
    f"int exercise_{vo}(const {c} *a, {c} *b) {{ "
    f"if (a != b) abort(); *b = 1; if (*a != 1) abort(); mark('U'); return 1; }}\n"
    for vo, c in SCALARS if vo != "char4")
TYPED_PROVIDER += "void read_char4(const uint32_t *p) { if (!p) abort(); mark('U'); }\n"
BORROW_PROGRAM = TYPED_DECL + '''
exception Problem { int64 codeValue; }
int64 fail_arg() { throw Problem(7); }
void main() {
    unsafe {
        own NativeResource pOwner = new NativeResource(open_c_int(1), close_c_int);
        print(typed_first(pOwner, pOwner, set_int(pOwner, 12)));
        print(typed_last(set_int(pOwner, 20), pOwner, pOwner));
        print(observe("ok", pOwner));
        own NativeResource copyOwner = new NativeResource(copy_int(pOwner), close_c_int);
        print(typed_first(copyOwner, copyOwner, 21));
        own NativeResource constOwner = new NativeResource(open_const(1), close_const);
        print(read_char(constOwner));
        try { print(typed_first(pOwner, pOwner, fail_arg())); }
        catch (Problem errorValue) { print(errorValue.codeValue); }
    }
}
'''
MATRIX_PROGRAM = TYPED_DECL + 'void main() { unsafe {\n' + "".join(
    f"{{ own NativeResource owner{vo} = new NativeResource(open_{vo}(1), close_{vo}); "
    f"print(exercise_{vo}(owner{vo}, owner{vo})); }}\n"
    for vo, _ in SCALARS if vo != "char4") + '''
    own NativeResource char4 = new NativeResource(open_char4(1), close_char4);
    write_char4(char4, 0);
    alias_char4(char4, char4, 0);
    read_char4(char4);
} }
'''
TYPED_PROGRAM = TYPED_DECL + '''
exception Problem { int64 codeValue; }
int64 fail_arg() { throw Problem(7); }
void throwing() {
    unsafe { own NativeResource pOwner = new NativeResource(open_c_char(1), close_c_char); throw Problem(8); }
}
void ordered() {
    unsafe {
        own NativeResource firstOwner = new NativeResource(open_c_char(1), close_c_char);
        own NativeResource secondOwner = new NativeResource(open_const(1), close_const);
    }
}
void main() {
    unsafe {
        own NativeResource nullOwner = new NativeResource(open_c_char(0), close_c_char);
        print(nullOwner.isOpen()); nullOwner.close();
        own NativeResource textOwner = new NativeResource(open_c_char(1), close_c_char);
        print(textOwner.copyUtf8Z(3));
        textOwner.close(); textOwner.close(); print(textOwner.isOpen());
        own NativeResource constOwner = new NativeResource(open_const(1), close_const);
        print(constOwner.copyUtf8Z(3));
        own NativeResource constNull = new NativeResource(open_const(0), close_const);
        print(constNull.isOpen());
        own NativeResource nullableRelease = new NativeResource(open_c_char(1), close_nullable);
        nullableRelease.close();
    }
    ordered();
    try { throwing(); } catch (Problem errorValue) { print(errorValue.codeValue); }
    try { unsafe { own NativeResource pOwner = new NativeResource(open_c_char(fail_arg()), close_c_char); } }
    catch (Problem argError) { print(argError.codeValue); }
''' + "".join(
    f'    unsafe {{ own NativeResource owner{vo} = new NativeResource(open_{vo}(1), close_{vo}); }}\n'
    for vo, _ in SCALARS) + '}\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    ar = find_archiver(cc) if os.name != "nt" else None
    data = json.loads((FIXTURES / "interop/resources/native_resource_cases.json").read_text(encoding="utf-8"))
    declarations = data["declarations"]
    with tempfile.TemporaryDirectory(prefix="native-resource-tests-") as directory:
        root = Path(directory)
        source, output = root / "program.meo", root / "program.c"
        header, provider = root / "api.h", root / "api.c"
        obj, archive, marker = root / "api.o", root / "api.a", root / "calls"

        def require_cc(arguments):
            status, text = run_command([cc, *arguments], root)
            if status:
                raise RuntimeError(f"C compiler resource fixture failed: {text}")

        def build(program, name, message):
            source.write_text("import std.console { print }; " + program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status:
                raise RuntimeError(f"{message}: {text}")
            probe = root / name
            if os.name == "nt":
                build_windows_executable(compiler, probe, [FIXTURES / "memory/allocations/providers/allocation_probe.c", archive], root,
                                         include_dirs=[root], extra_flags=["-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS"])
            else:
                require_cc(["-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-I", root, "-o", probe,
                             FIXTURES / "memory/allocations/providers/allocation_probe.c", archive])
            return probe

        def balanced():
            events = marker.read_text(encoding="utf-8") if marker.exists() else ""
            opened = 0
            for event in events:
                if event == "O":
                    opened += 1
                elif event == "C":
                    opened -= 1
                    if opened < 0:
                        raise RuntimeError(f"Duplicate native release: {events}")
                elif event not in ("U", "N", "A", "B"):
                    raise RuntimeError(f"Invalid native event: {events}")
            if opened:
                raise RuntimeError(f"Native resource leaked: {events}")
            if marker.exists():
                marker.unlink()
            return events

        def allocation_positions(probe):
            status, text = run_command([probe, "count"], root)
            balanced()
            count = re.search(r"allocation attempts (\d+)", text)
            if status or not count or not int(count[1]):
                raise RuntimeError(f"missing resource allocation count: {text}")
            return range(1, int(count[1]) + 1)

        header.write_text(data["header"] + TYPED_HEADER + STRUCT_HEADER + ALIAS_HEADER, encoding="utf-8")
        provider.write_text(data["provider"] + STRUCT_HEADER + TYPED_PROVIDER + STRUCT_PROVIDER + ALIAS_PROVIDER, encoding="utf-8")
        if os.name == "nt":
            build_windows_coff_archive(compiler, provider, archive, root)
        else:
            require_cc(["-c", "-o", obj, provider])
            status, text = run_command([ar, "rcs", archive, obj], root)
            if status:
                raise RuntimeError(f"Native resource archive failed: {text}")
        probe = build(data["program"], "probe.exe", "Resource fixture failed to compile")
        expected = "true\n42\nfalse\nfalse\n8\n7"
        status, text = run_command([probe], root)
        events = balanced()
        if status or text != expected or events != "OUCNOCOCOCOC":
            raise RuntimeError(f"Resource lifetime fixture failed ({events}): {text}")
        for failure in allocation_positions(probe):
            status, text = run_command([probe, failure], root)
            events = balanced()
            if status != 1 or not re.search(
                r"MEO (object allocation|string allocation|native string allocation|native buffer allocation|exception storage|out of memory)", text
            ):
                raise RuntimeError(f"Resource failure {failure} did not clean up ({events}): {text}")

        probe = build(TYPED_PROGRAM, "typed.exe", "Typed resource fixture failed to compile")
        expected_typed = "false\nhi\nfalse\nhi\nfalse\n8\n7"
        expected_events = "NOACONOACBCOOBCACOAC" + "".join(
            "OAC" if vo == "c_char" else "OC" for vo, _ in SCALARS)
        status, text = run_command([probe], root)
        events = balanced()
        if status or text != expected_typed or events != expected_events:
            raise RuntimeError(f"Typed resource lifetime failed ({events}): {text}")
        for typed_failure in allocation_positions(probe):
            status, text = run_command([probe, typed_failure], root)
            events = balanced()
            if status != 1 or not re.search(
                r"MEO (object allocation|string allocation|native string allocation|native buffer allocation|exception storage|out of memory)", text
            ):
                raise RuntimeError(f"Typed failure {typed_failure} leaked ({events}): {text}")
        probe = build(BORROW_PROGRAM, "borrow.exe", "Typed borrow fixture failed to compile")
        expected_borrow = "13\n21\n21\n22\n104\n7"
        status, text = run_command([probe], root)
        events = balanced()
        if status or text != expected_borrow or events != "OUUUUUOUOUBCCC":
            raise RuntimeError(f"Typed borrow failed ({events}): {text}")
        for borrow_failure in allocation_positions(probe):
            status, text = run_command([probe, borrow_failure], root)
            events = balanced()
            if status != 1 or not re.search(
                r"MEO (object allocation|string allocation|native string allocation|native buffer allocation|exception storage|out of memory)", text
            ):
                raise RuntimeError(f"Typed borrow failure {borrow_failure} leaked ({events}): {text}")
        struct_program = STRUCT_DECL + '''
void main() { unsafe {
    own NativeResource nullOwner = new NativeResource(open_record(0), close_record);
    print(nullOwner.isOpen()); nullOwner.close();
    own NativeResource constOwner = new NativeResource(open_const_record(1), close_const_record);
    print(constOwner.isOpen()); print(read_record(constOwner)); constOwner.close(); constOwner.close();
    own NativeResource recordOwner = new NativeResource(open_record(1), close_record);
    print(borrow_record(recordOwner, 0) ?? 0);
    print(use_record(recordOwner, recordOwner, 0));
} }
'''
        probe = build(struct_program, "struct-resource.exe", "Struct resource fixture failed to compile")
        generated = output.read_text(encoding="utf-8")
        if not re.search(r"meo_native_intmax_result\([^\n]*leaf\.s", generated) or not re.search(
                r"meo_native_uintmax_result\([^\n]*leaf\.u", generated):
            raise RuntimeError("Nested native integer validation guards were not emitted")
        for struct_failure in range(0, 100):
            status, text = run_command([probe] + ([struct_failure] if struct_failure else []), root)
            events = balanced()
            if status == 0 and text == "false\ntrue\n65\n42\n66":
                if events != "NOUCOUUC":
                    raise RuntimeError(f"Struct resource lifetime failed ({events}): {text}")
                if struct_failure:
                    break
            elif not struct_failure or status != 1 or not re.search(
                    r"MEO (object allocation|string allocation|native string allocation|native buffer allocation|exception storage|out of memory)", text):
                raise RuntimeError(f"Struct resource allocation failure {struct_failure} ({events}): {text}")
        else:
            raise RuntimeError("Struct resource allocation sweep exceeded its limit")
        # Providers actually malloc/free. Duplicate releases abort in native_close,
        # and the event log also verifies exactly one release per original owner.
        alias_diagnostic = "native factory result aliases a borrowed NativeResource handle"
        for opener, closer, call in (
            ("open_record(1)", "close_record", "alias_record(aOwner, bOwner, aOwner, MODE)"),
            ("open_const_record(1)", "close_const_record", "alias_const_record(aOwner, bOwner, MODE)"),
            ("open_c_int(1)", "close_c_int", "alias_int(aOwner, bOwner, aOwner, MODE)"),
            ("open_const_int(1)", "close_const_int", "alias_const_int(aOwner, bOwner, MODE)"),
            ('native_open("x", 1)', "native_close", "alias_void(aOwner, bOwner, aOwner, MODE)"),
            ("open_record(1)", "close_record", "alias_mixed(aOwner, bOwner, MODE)"),
        ):
            for mode in (0, 1, 2, 3, 4) if "record" in call else (0, 1, 2, 3):
                program = declarations + TYPED_DECL + STRUCT_DECL + ALIAS_DECL + '''
exception Problem { int64 codeValue; }
int64 fail_mode() { throw Problem(7); }
void main() { unsafe {
    own NativeResource aOwner = new NativeResource(OPEN, CLOSE);
    own NativeResource bOwner = new NativeResource(OPEN, CLOSE);
    try { own NativeResource skipOwner = new NativeResource(THROW_CALL, CLOSE); }
    catch (Problem errorValue) { print(errorValue.codeValue); }
    own NativeResource newOwner = new NativeResource(CALL, CLOSE);
    print(newOwner.isOpen());
} }
'''
                program = (program.replace("OPEN", opener).replace("CLOSE", closer)
                           .replace("THROW_CALL", call.replace("MODE", "fail_mode()"))
                           .replace("CALL", call.replace("MODE", str(mode))))
                probe = build(program, "alias.exe", "Factory alias fixture failed to compile")
                for alias_failure in range(0, 100):
                    status, text = run_command([probe] + ([alias_failure] if alias_failure else []), root)
                    events = balanced()
                    expected_events = "OOUNCC" if mode == 0 else "OOUOCCC" if mode == 1 else "OOUCC"
                    done = ((status == 0 and text == "7\n" + ("false" if mode == 0 else "true"))
                            if mode < 2 else status == 1 and alias_diagnostic in text)
                    if done:
                        if events != expected_events:
                            raise RuntimeError(f"Factory alias release count ({call}, {mode}): {events}: {text}")
                        if alias_failure:
                            break
                    elif not alias_failure or status != 1 or not re.search(
                            r"MEO (object allocation|string allocation|native string allocation|native buffer allocation|exception storage|out of memory)", text):
                        raise RuntimeError(f"Factory alias failure ({call}, {mode}, {alias_failure}): {events}: {text}")
                else:
                    raise RuntimeError("Factory alias allocation/fatal sweep exceeded its limit")
        probe = build(STRUCT_DECL + ALIAS_DECL + '''
exception Problem { int64 codeValue; }
void main() { unsafe {
    own NativeResource originalOwner = new NativeResource(open_record(1), close_record);
    try {
        own NativeResource copyOwner = new NativeResource(reuse_record_bad(originalOwner), close_record);
    } catch (Problem errorValue) { print(errorValue.codeValue); }
} }
''', "same-object.exe", "Same-object factory fixture failed to compile")
        status, text = run_command([probe], root)
        events = balanced()
        if status != 1 or alias_diagnostic not in text or "invalid Unicode scalar" in text or events != "OC":
            raise RuntimeError(f"Same-object factory did not fail before validation/release once ({events}): {text}")
        for mode, operation, expected_events in (
            (1, "use_record(pOwner, pOwner, 1);", "OUC"),
            (1, "borrow_record(pOwner, 1);", "OUC"),
            (1, "own NativeResource newOwner = new NativeResource(copy_record_bad(pOwner), close_record);", "OOCC"),
            (2, "use_record(pOwner, pOwner, 0);", "OC"),
        ):
            probe = build(STRUCT_DECL + f'''
void main() {{ unsafe {{
    NativeResource pOwner = new NativeResource(open_record({mode}), close_record);
    {operation}
}} }}
''', "struct-invalid.exe", "Struct validation fixture failed to compile")
            status, text = run_command([probe], root)
            events = balanced()
            if status != 1 or "invalid Unicode scalar" not in text or events != expected_events:
                raise RuntimeError(f"Struct validation leaked ({events}): {text}")
            if operation.startswith("NativeResource newOwner"):
                for failure_index in range(1, 100):
                    status, text = run_command([probe, failure_index], root)
                    events = balanced()
                    if status == 1 and "invalid Unicode scalar" in text:
                        if events != "OOCC":
                            raise RuntimeError(f"Struct factory fatal cleanup failed ({events}): {text}")
                        break
                    if status != 1 or not re.search(
                            r"MEO (object allocation|string allocation|native string allocation|native buffer allocation|exception storage|out of memory)", text):
                        raise RuntimeError(f"Struct factory allocation failure {failure_index} ({events}): {text}")
                else:
                    raise RuntimeError("Struct factory allocation sweep exceeded its limit")
        probe = build(STRUCT_DECL + '''
void main() { unsafe {
    own NativeResource pOwner = new NativeResource(open_record(0), close_record);
    read_record(pOwner);
} }
''', "struct-null.exe", "Null struct borrow fixture failed to compile")
        status, text = run_command([probe], root)
        events = balanced()
        if status != 1 or "native resource is closed" not in text or events != "N":
            raise RuntimeError(f"Null struct borrow was not rejected ({events}): {text}")
        for body, error in (
            ("own NativeResource pOwner = new NativeResource(open_record(1), close_other);", "matching pointer"),
            ("own NativeResource pOwner = new NativeResource(open_const_record(1), close_record);", "matching pointer"),
            ("own NativeResource pOwner = new NativeResource(open_record(1), close_const_record);", "matching pointer"),
            ("own NativeResource pOwner = new NativeResource(open_const_record(1), close_const_record); use_record(pOwner, pOwner, 0);", "const NativeResource"),
            ("own NativeResource pOwner = new NativeResource(open_record(1), close_record); close_other(pOwner);", "identical native pointee"),
        ):
            source.write_text(STRUCT_DECL + f"void main() {{ unsafe {{ {body} }} }}", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or error not in text:
                raise RuntimeError(f"Expected struct resource rejection '{error}': {text}")
        for declaration in (
            'extern "C" c_owned Missing open();',
            'enum Plain { Zero } extern "C" c_owned Plain open();',
        ):
            source.write_text(declaration + " void main() {}", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "already-defined C struct" not in text:
                raise RuntimeError(f"Expected incomplete struct rejection: {text}")
        for original, replacement in (
            ("struct Record *open_record(int);", "const struct Record *open_record(int);"),
            ("void close_record(struct Record *);", "void close_record(struct Other *);"),
            ("const struct Record *open_const_record(int);", "struct Record *open_const_record(int);"),
        ):
            source.write_text("import std.console { print }; " + struct_program, encoding="utf-8")
            header.write_text((data["header"] + TYPED_HEADER + STRUCT_HEADER).replace(original, replacement), encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "C header signature validation failed" not in text:
                raise RuntimeError(f"Struct header mismatch was not rejected ({original}): {text}")
        header.write_text(data["header"] + TYPED_HEADER + STRUCT_HEADER, encoding="utf-8")
        probe = build(MATRIX_PROGRAM, "borrow-matrix.exe", "Typed borrow matrix failed to compile")
        status, text = run_command([probe], root)
        events = balanced()
        matrix_events = "".join("OUAC" if vo == "c_char" else "OUC"
                                for vo, _ in SCALARS if vo != "char4") + "OUUUC"
        if status or text != "\n".join("1" for vo, _ in SCALARS if vo != "char4") or events != matrix_events:
            raise RuntimeError(f"Typed borrow matrix failed ({events}): {text}")
        for operation, expected_events in (
            ("write_char4(pOwner, 1);", "OUC"),
            ("alias_char4(pOwner, pOwner, 1);", "OUC"),
            ("own NativeResource resultOwner = new NativeResource(open_bad(pOwner), close_c_char);", "OOACC"),
        ):
            program = TYPED_DECL + '''
void main() { unsafe {
    own NativeResource pOwner = new NativeResource(open_char4(1), close_char4);
    ''' + operation + '''
} }
'''
            probe = build(program, "borrow-invalid.exe", "Typed char4 validation fixture failed to compile")
            status, text = run_command([probe], root)
            events = balanced()
            if status != 1 or "invalid Unicode scalar" not in text or events != expected_events:
                raise RuntimeError(f"Typed char4 validation leaked ({events}): {text}")
        probe = build(TYPED_DECL + '''
void main() { unsafe {
    own NativeResource pOwner = new NativeResource(open_invalid_char4(), close_char4);
    read_char4(pOwner);
} }
''', "borrow-invalid-input.exe", "Typed char4 input fixture failed to compile")
        status, text = run_command([probe], root)
        events = balanced()
        if status != 1 or "invalid Unicode scalar" not in text or events != "OC":
            raise RuntimeError(f"Invalid typed char4 input was used ({events}): {text}")

        # A closed resource is checked only after all argument evaluation,
        # including a throwing later argument; no provider call may occur.
        for call in ("typed_first(pOwner, pOwner, fail_arg())",
                     "use_void_last(voidOwner, fail_arg())"):
            program = declarations + TYPED_DECL + '''
exception Problem { int64 codeValue; }
int64 fail_arg() { throw Problem(7); }
void main() { unsafe {
    own NativeResource pOwner = new NativeResource(open_c_int(1), close_c_int);
    own NativeResource voidOwner = new NativeResource(native_open("x", 1), native_close);
    bool closeValue = true;
    if (closeValue) { pOwner.close(); voidOwner.close(); }
    try { ''' + call + '''; } catch (Problem errorValue) { print(errorValue.codeValue); }
} }
'''
            probe = build(program, "borrow-throw.exe", "Late resource check fixture failed to compile")
            status, text = run_command([probe], root)
            events = balanced()
            if status or text != "7" or events != "OOCC":
                raise RuntimeError(f"Resource checked before argument evaluation ({events}): {text}")
        for call in ("typed_first(pOwner, pOwner, set_int(otherOwner, 4))",
                     "typed_last(set_int(otherOwner, 4), pOwner, pOwner)",
                     "use_void_last(voidOwner, set_int(otherOwner, 4))"):
            program = declarations + TYPED_DECL + '''
void main() { unsafe {
    own NativeResource pOwner = new NativeResource(open_c_int(1), close_c_int);
    own NativeResource otherOwner = new NativeResource(open_c_int(1), close_c_int);
    own NativeResource voidOwner = new NativeResource(native_open("x", 1), native_close);
    bool closeValue = true;
    if (closeValue) { pOwner.close(); voidOwner.close(); }
    ''' + call + ''';
} }
'''
            probe = build(program, "borrow-closed.exe", "Closed typed borrow fixture failed to compile")
            status, text = run_command([probe], root)
            events = balanced()
            if status != 1 or "native resource is closed" not in text or events != "OOOCCUC":
                raise RuntimeError(f"Closed resource call or cleanup failed ({events}): {text}")
        bad_program = TYPED_DECL + '''
void main() { char4 chValue = 'a'; unsafe {
    own NativeResource pOwner = new NativeResource(open_bad(chValue), close_c_char);
} }
'''
        probe = build(bad_program, "typed-bad.exe", "Typed bad char4 fixture failed to compile")
        status, text = run_command([probe], root)
        events = balanced()
        if status != 1 or "invalid Unicode scalar" not in text or events != "OAC":
            raise RuntimeError(f"Typed post-call failure leaked ({events}): {text}")
        probe = build(bad_program.replace("char4 chValue = 'a'", "char4? chValue = 'a'")
                      .replace("open_bad(chValue)", "open_bad_nullable(chValue)"),
                      "typed-bad-nullable.exe", "Typed nullable bad char4 fixture failed to compile")
        status, text = run_command([probe], root)
        events = balanced()
        if status != 1 or "invalid Unicode scalar" not in text or events != "OAC":
            raise RuntimeError(f"Typed nullable post-call failure leaked ({events}): {text}")

        for program, name, message, error in (
            (declarations + ' void main() { unsafe { own NativeResource resource = new NativeResource(native_open("x", 1), native_close); bool closeValue = true; if (closeValue) { resource.close(); } print(native_use(resource)); } }',
             "closed.exe", "Closed resource fixture failed to compile", "native resource is closed"),
            (declarations + ' void main() { unsafe { own NativeResource resource = new NativeResource(native_open("x", 1), native_close); own NativeBuffer buffer = new NativeBuffer(1); print(buffer[1]); } }',
             "fault.exe", "Resource runtime fault fixture failed to compile", "index out of bounds"),
        ):
            probe = build(program, name, message)
            status, text = run_command([probe], root)
            events = balanced()
            if status != 1 or error not in text or events != "OC":
                raise RuntimeError(f"Resource failure '{error}' was not cleaned up ({events}): {text}")

        for case in data["cases"]:
            source.write_text(case["Source"], encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or case["Error"] not in text:
                raise RuntimeError(f"Expected resource rejection '{case['Error']}': {text}")
        typed_rejections = [
            ('new NativeResource(open_c_char(1), close_const)', "matching pointer"),
            ('new NativeResource(open_const(1), close_c_char)', "matching pointer"),
            ('new NativeResource(open_c_char(1), close_c_int)', "matching pointer"),
            ('new NativeResource(open_c_char(1), native_close)', "matching pointer"),
            ('new NativeResource(borrowed_char(), close_c_char)', "direct external factory"),
        ]
        for expression, error in typed_rejections:
            source.write_text(declarations + TYPED_DECL +
                              f"void main() {{ unsafe {{ NativeResource pOwner = {expression}; }} }}",
                              encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or error not in text:
                raise RuntimeError(f"Expected typed resource rejection '{error}': {text}")
        for body, error in (
            ("open_c_char(1);", "owned C pointer result"),
            ("own NativeResource pOwner = new NativeResource(open_const(1), close_const); native_use(pOwner);",
             "const NativeResource"),
            ("own NativeResource pOwner = new NativeResource(open_const(1), close_const); set_int(pOwner, 1);",
             "identical native pointee"),
            ("own NativeResource pOwner = new NativeResource(open_const(1), close_const); close_c_char(pOwner);",
             "const NativeResource"),
            ("own NativeResource pOwner = new NativeResource(open_c_char(1), close_c_char); close_c_char(pOwner);",
             "release function cannot borrow"),
            ("own NativeResource pOwner = new NativeResource(open_const(1), close_const); close_const(pOwner);",
             "release function cannot borrow"),
            ("own NativeResource pOwner = new NativeResource(open_c_long(1), close_c_long); typed_first(pOwner, pOwner, 0);",
             "identical native pointee"),
            ('own NativeResource pOwner = new NativeResource(native_open("x", 1), native_close); typed_first(pOwner, pOwner, 0);',
             "identical native pointee"),
        ):
            source.write_text(declarations + TYPED_DECL + f"void main() {{ unsafe {{ {body} }} }}",
                              encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or error not in text:
                raise RuntimeError(f"Expected typed resource rejection '{error}': {text}")
        for original, replacement in (
            ("char *open_c_char(int);", "const char *open_c_char(int);"),
            ("void close_c_char(char *);", "void close_c_char(const char *);"),
            ("const char *open_const(int);", "char *open_const(int);"),
            ("void close_const(const char *);", "void close_const(char *);"),
        ):
            source.write_text("import std.console { print }; " + TYPED_PROGRAM, encoding="utf-8")
            header.write_text((data["header"] + TYPED_HEADER).replace(original, replacement), encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "C header signature validation failed" not in text:
                raise RuntimeError(f"Typed header mismatch was not rejected ({original}): {text}")
        source.write_text("import std.console { print }; " + data["program"], encoding="utf-8")
        header.write_text(data["header"].replace("int64_t native_use(void *);", "int64_t native_use(const void *);"),
                          encoding="utf-8")
        status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
        if status == 0 or "C header signature validation failed" not in text:
            raise RuntimeError(f"Resource header mismatch was not rejected: {text}")
        from tests.interop.resources.native_resource_alias_library_tests import check_library
        check_library(compiler, cc)
        print(f"PASS native resources (including {failure} void, {typed_failure} typed and "
              f"{borrow_failure} borrow allocation failures)")


if __name__ == "__main__":
    main()
