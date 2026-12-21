"""Cross-check explicit substitutions against docs/design/type-capabilities.md."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import tempfile


BOUNDS = "value unmanaged numeric integer hashable object message".split()
# Expected sets are independent of the compiler's implication rules.
ROWS = {
    "value unmanaged numeric integer hashable message": "int8 int16 int32 int64 uint8 uint16 uint32 uint64",
    "value unmanaged numeric message": "float32 float64",
    "value unmanaged hashable message": "bool char4 Mode Bits int64? Plain Pair<int64>",
    "value hashable message": "string string? Text Text? Pair<string>",
    "value unmanaged message": "float64? Vector",
    "value message": "Mixed",
    "value unmanaged hashable": "Sender<int64> Receiver<int64> Record",
    "value": "Action WithAction",
    "object": "Base Child Box<int64>",
    "": ("Face List<int64> Map<string,int64> Set<int64> NativeResource NativeBuffer NativeView "
         "NativeCallback Task<void> Isolate<void> Channel<int64> NativePtr NativeConstPtr "
         "Opaque Address Nested Nested? Failure void net.TcpStream net.TcpListener process.ChildProcess native.Utf8Decoder"),
}
OWNERS = set("List Map Set NativeResource NativeBuffer NativeView NativeCallback Task Isolate "
             "Channel TcpStream TcpListener ChildProcess Utf8Decoder".split())
PRELUDE = """
enum Mode : int8 { Low = 0, High = 1 }
flags Bits : uint8 { First, Second }
alias Action = void Function();
exception Failure { int64 v_code; }
interface Face {}
interface Tagged<X : value> {}
class TagText implements Tagged<string> {}
class Base implements Face {}
class TaggedChild extends Base implements Tagged<int64> {}
class Child extends Base {}
class Box<X : value> {}
struct Plain { int64 v_x; }
struct Text { string v_data; }
struct Pair<X : value> { X v_data; }
struct Vector { float64 v_x; }
struct Mixed { Text v_text; Vector v_vector; }
struct WithAction { Action v_call; }
"""
# Only these arguments need Clang header validation. Keep each unrelated
# substitution independent of the C toolchain.
NATIVE_PRELUDE = """
extern "C" struct Opaque;
extern "C" struct Record { int64 v_number as "number"; }
extern "C" struct Address { NativePtr v_ptr as "ptr"; }
struct Nested { Address v_data; }
"""
HEADER = """#include <stdint.h>
struct Opaque;
struct Record { int64_t number; };
struct Address { void *ptr; };
"""
# Each case forces one concrete instantiation. A rejected declaration cannot
# mask another failing substitution in the same translation unit.
SITES = {
    "function": ("void check<T : B>() {}", "check<A>();"),
    "method": ("class Host { static void check<T : B>() {} }", "Host.check<A>();"),
    "alias": ("alias Check<T : B> = void Function();", "Check<A> v_fn;"),
    "class": ("class Check<T : B> {}", "Check<A> w_item;"),
    "interface": ("interface Check<T : B> {}", "Check<A> w_item;"),
    "struct": ("struct Check<T : B> { T v_item; }", "Check<A> v_item;"),
}


def cases(site):
    for bound in BOUNDS:
        if site == "struct" and bound == "object":
            # The declaration itself is illegal, regardless of substitution.
            yield bound, "Child", False
            continue
        for allowed, types in ROWS.items():
            for argument in types.split():
                yield bound, argument, bound in allowed.split()
    for bound, yes, no in [
        ("numeric & hashable", "int64", "float64 string"),
        ("hashable & message", "Text", "Receiver<int64> Vector"),
        ("unmanaged & message", "Plain", "Text Record"),
    ]:
        yield bound, yes, True
        for argument in no.split():
            yield bound, argument, False
    if site != "struct":
        for bound, yes, no in [
            ("Base", "Child", "Box<int64>"),
            ("Face", "Child", "Box<int64>"),
            ("Base & Tagged<int64>", "TaggedChild", "Child"),
            ("Tagged<string>", "TagText", "TaggedChild"),
        ]:
            yield bound, yes, True
            yield bound, no, False


def programs(site):
    if site == "nesting":
        for depth in (64, 128, 129):
            nested = "Layer<" * depth + "Leaf" + ">" * depth
            program = ("class Leaf {}\nclass Layer<T : object> { T w_next; }\n"
                       f"void main() {{ {nested} w_first; {nested} w_second; }}\n")
            diagnostic = "generic type nesting limit exceeded" if depth > 128 else None
            yield f"nesting {depth}", program, depth <= 128, diagnostic
        return
    if site == "implications":
        # Every substitution admitted by the interface must also be accepted
        # by the implementation. Keep the expected relation independent.
        implied = {
            "integer": "value unmanaged numeric integer hashable message",
            "numeric": "value unmanaged numeric message",
            "unmanaged": "value unmanaged",
            "hashable": "value hashable",
            "message": "value message",
            "value": "value",
            "object": "object",
            "numeric & hashable": "value unmanaged numeric integer hashable message",
        }
        for given, allowed in implied.items():
            for required in BOUNDS:
                program = (f"interface Api {{ void run<T : {given}>(); }}\n"
                           f"class Impl implements Api {{ void run<X : {required}>() {{}} }}\n"
                           "void main() {}\n")
                yield f"{given} implies {required}", program, required in allowed.split(), None
        return
    imports = "module main;\nimport builtin.net as net;\nimport builtin.process as process;\nimport builtin.native as native;\n"
    if site == "function":
        yield "built-in imports", imports + "void main() {}\n", True, None
    decl, use = SITES[site]
    for bound, argument, expected in cases(site):
        body = use.replace("<A>", f"<{argument}>")
        native = argument.rstrip("?") in {"Opaque", "Record", "Address", "Nested"}
        prelude = PRELUDE + (NATIVE_PRELUDE if native else "")
        program = (prelude + decl.replace(": B", ": " + bound)
                   + "\nvoid main() { " + body + " }\n")
        if "." in argument:
            program = imports + program
        name = argument.partition("<")[0].split(".")[-1]
        diagnostic = f"owner type '{name}' cannot be used as a generic type argument" if name in OWNERS else None
        yield f"{site}<{argument}> : {bound}", program, expected, diagnostic


def check_site(compiler, site):
    counts = Counter()
    with tempfile.TemporaryDirectory(prefix="vo4-matrix-") as directory:
        root = Path(directory) / "main"
        root.mkdir()
        source, output, header = root / "main.vo4", root / "main.c", root / "api.h"
        header.write_text(HEADER)
        for label, program, expected, diagnostic in programs(site):
            source.write_text(program)
            output.unlink(missing_ok=True)
            headers = ["--c-header", header] if NATIVE_PRELUDE in program else []
            command = [compiler, "--emit-c", *headers, source, output]
            result = subprocess.run(command, cwd=root, capture_output=True, text=True, timeout=15)
            error = result.stderr.strip()
            if diagnostic and diagnostic not in error:
                raise RuntimeError(f"{label}: missing diagnostic {diagnostic}: {error}")
            # A driver error or broken import must never satisfy a negative case.
            rejected = diagnostic is not None or any(reason in error for reason in (
                "type argument", "generic argument", "generic value argument", "expected an identifier",
                "supported only as a strong local", "cannot be used as an object reference",
                "unknown generic struct", "unknown struct", "unknown class",
                "channel messages require", "expected 'value', got 'object'",
                "constraints incompatible with interface",
            ))
            if (result.returncode != int(not expected) or output.exists() != expected
                    or (not expected and (not rejected or "internal error" in error))):
                raise RuntimeError(f"{label}, expected success={expected}, "
                                   f"got status {result.returncode}\n{error}")
            counts[expected] += 1
    print(f"PASS {site}: {counts[True]} accepted, {counts[False]} rejected", flush=True)
    return counts


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve()
    with ThreadPoolExecutor(max_workers=3) as pool:
        results = pool.map(lambda site: check_site(compiler, site), [*SITES, "implications", "nesting"])
        counts = sum(results, Counter())
    print(f"PASS generic matrix: {counts[True]} accepted, {counts[False]} rejected")


if __name__ == "__main__":
    main()
