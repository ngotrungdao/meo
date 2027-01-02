"""Check generated dependencies and measure a small cross-revision source baseline."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import shutil
import statistics
import subprocess
import tempfile
import time


def selective_package(compiler, root):
    package = root / "sample"
    src = package / "src/sample/main.meo"
    src.parent.mkdir(parents=True)
    manifest = package / "meo.toml"
    config = ('[package]\nname="sample"\nkind="application"\n[native]\n'
              'sources=["base.h","one.h","two.h"]\n[native.select]\n'
              '"one.h"=["first"]\n"two.h"=["second"]\n')
    manifest.write_text(config)
    # Backward, cross-file and address-taken references need a fixed point.
    (package / "base.h").write_text(
        "// meo:auto\nstatic int64_t leaf(void) { return 7; }\n// meo:end\n"
        "// meo:auto\nstatic int64_t middle(void) { return leaf(); }\n// meo:end\n"
        "// meo:auto\nstatic int64_t mid(void) { return 0; }\n#error dead prefix\n// meo:end")
    # Grow both arrays, follow a reverse chain and keep an unreachable
    # cycle out. ab and bA collide in the selector's hash table.
    with (package / "base.h").open("a") as stream:
        stream.write("\n// meo:auto\nstatic int64_t ab(void) { return middle(); }\n"
                     "static int64_t alias(void) { return ab(); }\n// meo:end\n"
                     "// meo:auto\nstatic int64_t bA(void) { return 0; }\n#error collision\n// meo:end\n"
                     "// meo:auto\nstatic int dead_a(void) { return dead_b(); }\n// meo:end\n"
                     "// meo:auto\nstatic int dead_b(void) { return dead_a(); }\n// meo:end\n")
        previous = "alias"
        for i in range(96):
            stream.write(f"// meo:auto\nstatic int64_t step{i}(void) "
                         f"{{ return {previous}(); }}\n// meo:end\n")
            previous = f"step{i}"
        stream.write("// meo:auto\nstatic int64_t last(void) { return 0; }\n"
                     "#define KEEP_LAST 1\n// meo:end\n"
                     "/* last */\n#ifndef KEEP_LAST\n#error missing unmarked reference\n#endif\n")
    first = ("// meo:auto\nstatic int64_t first(void) {\n"
             "    int64_t (*callback)(void) = step95;\n    return callback();\n}\n// meo:end")
    (package / "one.h").write_text(first)
    declarations = ('module sample; extern "C" int64 first(); extern "C" int64 second(); '
                    'void dead() { unsafe { second(); } } ')
    src.write_text(declarations + 'void main() { unsafe { first(); } }')
    command = [compiler.resolve(), "build"]
    subprocess.run(command, cwd=package, check=True)
    for broken, diagnostic in [
        (first.replace("meo:auto", "meo:begin frist"), b"unknown native block symbol"),
        ("// meo:auto\n#define magic 1\n// meo:end", b"requires a static function"),
    ]:
        (package / "one.h").write_text(broken)
        failed = subprocess.run(command, cwd=package, capture_output=True)
        assert failed.returncode and diagnostic in failed.stderr, failed.stderr
    (package / "one.h").write_text(first)
    src.write_text(declarations + 'void main() { unsafe { second(); } }')
    failed = subprocess.run(command, cwd=package, capture_output=True)
    assert failed.returncode and b"two.h" in failed.stderr, failed.stderr
    src.write_text(declarations + 'void main() { unsafe { first(); } }')
    for invalid in ('"absent.h"=["first"]', '"one.h"=[]', '"one.h"=[42]',
                    '"one.h"=["first","frist"]', '"one.h"=["bad name"]', '"one.h"=["first","first"]'):
        manifest.write_text(config.split('"one.h"=')[0] + invalid)
        failed = subprocess.run(command, cwd=package, capture_output=True)
        assert failed.returncode and b"native.select" in failed.stderr, failed.stderr


def benchmark_cases(legacy=False):
    cases = [
        ("minimal", "", b""),
        ("list", "own List<int64> items = new List<int64>(); items.add(7); print(items.count());", b"1"),
        ("case", 'print("abc".toUpper());', b"ABC"),
        ("task", "own Task<int64> task = async { return 42; }; print(await task);", b"42"),
    ]
    return {name: (("" if legacy or not expected else "import std.console { print }; ")
                   + "void main() { " + body + " }", expected)
            for name, body, expected in cases}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--cc", required=True, type=Path)
    parser.add_argument("--baseline", action="store_true", help="Measure a compiler before runtime selection")
    parser.add_argument("--legacy", action="store_true", help="Use the pre-extraction global print")
    parser.add_argument("--save-c", type=Path, help="Keep verified C fixtures for target-only build measurements")
    args = parser.parse_args()
    if args.save_c:
        args.save_c.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        src, out, exe = (root / name for name in ("main.meo", "main.c", "main.exe"))
        print("compiler bytes", args.compiler.stat().st_size)
        if not args.baseline and not args.legacy:
            src.write_text('import std.console { print }; import std.process as p; '
                           'void dormant() { print("hello".trim().toUpper()); p.argumentCount(); dormant(); } '
                           'void main() {}')
            subprocess.run([args.compiler, "--emit-c", src, out], check=True)
            code = out.read_bytes()
            for symbol in (b"dormant", b"meo_text_trim(", b"meoConsoleWrite(", b"meoStreamPrefix(",
                           b"meoChildDrop(", b"meoProcessCount(", b"meo_text_to_upper("):
                if symbol in code:
                    raise RuntimeError(f"dead dependency emitted: {symbol}")
            src.write_text('void main() { " abc ".trim().slice(0, 2).repeat(2).contains("ab"); }')
            subprocess.run([args.compiler, "--emit-c", src, out], check=True)
            code = out.read_bytes()
            if code.count(b"static inline _Bool meo_text_contains(") != 1 or b"meoConsoleWrite(" in code:
                raise RuntimeError("expected one independent text implementation")
            helpers = (b"static void meo_text_trim_into(", b"static uint64_t meo_text_magnitude(",
                       b"static uint64_t meo_text_parse_decimal(", b"static void meo_text_to_upper(",
                       b"static uint8_t meo_text_try_parse_bool(", b"static uint32_t meo_text_try_parse_char4(",
                       b"static void meo_text_append_int(", b"static void meo_text_append_float(", b"static void meo_text_join(")
            for body, expected in [
                ('"abc".byteLength()', ()), ('" abc ".trim()', (0,)),
                ('"42".parseInt32()', (1,)), ('(42).toString()', (6,)),
                ('text.tryParseFloat32("1")', (2,)), ('string s = `${1.5}`', (7,)),
                ('"abc".toUpper()', (3,)), ('"true".parseBool()', (4,)),
                ('text.tryParseChar4("a")', (5,)),
                ('own List<string> wordsOwner = new List<string>(); wordsOwner.join(",")', (8,)),
                ('"1".trim().parseInt64(); "2".parseFloat64(); (3).toString()', (0, 1, 2, 6)),
            ]:
                src.write_text(('import std.text; ' if 'text.tryParse' in body else '') + 'void dead() { "0".parseFloat32(); "a".parseChar4(); } void main() { ' + body + '; }')
                subprocess.run([args.compiler, "--emit-c", src, out], check=True)
                code = out.read_bytes()
                for index, helper in enumerate(helpers):
                    if code.count(helper) != int(index in expected):
                        raise RuntimeError(f"wrong dependency for {body}: {helper}")
            src.write_text('class Settings { static string textValue2 = " a ".trim(); } '
                           'void main() { string valueData = Settings.textValue2; }')
            subprocess.run([args.compiler, "--emit-c", src, out], check=True)
            assert out.read_bytes().count(helpers[0]) == 1, "missing static initializer dependency"
            for package, body, live, dead in [
                ("console", 'p.write("ok");', "meoConsoleWrite", "meoConsoleRead meoConsoleArm"),
                ("console", "p.readLine();", "meoConsoleRead", "meoConsoleWrite meoConsoleArm"),
                ("process", "p.argumentCount();", "meoProcessCount", "meoProcessExit meoChildDrop"),
                ("filesystem", 'p.exists("x");', "meoFsInfo", "meoFsWorker meoFsSaveText meoFsNext"),
                ("filesystem", 'p.readTextAsync("x");', "meoFsWorker", "meoFsDirOpen meoFsSaveText"),
                ("net", 'own p.TcpListener l = p.listen("127.0.0.1", 0); l.localPort();',
                 "meoNetListen meoNetPort", "meoNetConnect meoNetAccept meoNetRead meoNetWrite"),
            ]:
                src.write_text(f"import std.{package} as p; void main() {{ {body} }}")
                subprocess.run([args.compiler, "--emit-c", src, out], check=True)
                code = out.read_bytes()
                for symbol in (live + " " + dead).split():
                    if (symbol.encode() + b"(" in code) != (symbol in live.split()):
                        raise RuntimeError(f"wrong {package} dependency: {symbol}")
                subprocess.run([args.cc, "-std=c99", "-fsyntax-only", out], check=True)
            selective_package(args.compiler, root)
            fixtures = TESTS
            subprocess.run([args.compiler, "--emit-c", fixtures / "language/text/runtime/unicode_case_queries.meo",
                            root / "program.c"], check=True)
            subprocess.run([args.cc, "-std=c99", "-O2", "-I", root, fixtures / "language/text/providers/unicode_case_probe.c",
                            "-lm", "-o", exe], check=True)
            subprocess.run([exe], check=True, timeout=30)
        for name, (program, expected) in benchmark_cases(args.legacy).items():
            src.write_text(program)
            samples = []
            for _ in range(6):
                start = time.perf_counter()
                subprocess.run([args.compiler, "--emit-c", src, out], check=True)
                samples.append(time.perf_counter() - start)
            code = out.read_bytes()
            if not args.baseline and not args.legacy:
                if any((symbol in code) != (name == "case") for symbol in (b"meo_text_to_upper(", b"meo_case_upper[]")):
                    raise RuntimeError(f"wrong case dependency for {name}")
                if b"meo_stream_wait(" in code:
                    raise RuntimeError(f"unused asynchronous support for {name}")
            start = time.perf_counter()
            subprocess.run([args.cc, "-std=c99", "-O2", out, "-lm", "-o", exe], check=True)
            build = time.perf_counter() - start
            if subprocess.check_output([exe], timeout=10).strip() != expected:
                raise RuntimeError(f"wrong output for {name}")
            if args.save_c:
                (args.save_c / f"{name}.c").write_bytes(code)
            probe_source = root / "program.c"
            probe_source.write_bytes(code)
            probe = root / "allocation_probe.exe"
            subprocess.run([args.cc, "-std=c99", "-O2", "-DMEO_RUNTIME_VALIDATE",
                            "-DMEO_COUNT_ATTEMPTS", "-I", root,
                            TESTS / "memory/allocations/providers/allocation_probe.c",
                            "-lm", "-o", probe], check=True)
            report = subprocess.check_output([probe, "count"], text=True,
                                             stderr=subprocess.STDOUT, timeout=10)
            allocation_line = report.strip().splitlines()[-1]
            if not allocation_line.startswith("allocation attempts "):
                raise RuntimeError(f"missing allocation count for {name}: {report}")
            print(name, len(code), exe.stat().st_size, round(statistics.median(samples[1:])*1000, 2),
                  round(build*1000, 2), allocation_line)


if __name__ == "__main__":
    main()
