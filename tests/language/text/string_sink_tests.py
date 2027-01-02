"""Exercise c_out string from an independent package and instrumented C."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import shutil
import tempfile

from tests.stdlib.packages.package_independence_tests import package, run
from tests.support.test_support import build_windows_executable, run_command, sweep_utf8_allocations


API = """
extern "C" atomic_safe c_out string sampleBuild(c_in string inputValue, int64 modeValue);
extern "C" c_out string sampleEmpty();
public string build(string inputValue, int64 modeValue) {
    unsafe { return sampleBuild(inputValue, modeValue); }
}
public string empty() { unsafe { return sampleEmpty(); } }
"""
HEADER = """
#include <stdint.h>
void sampleBuild(const struct meo_string_sink *, struct meo_utf8_view, int64_t);
void sampleEmpty(const struct meo_string_sink *);
"""
NATIVE = r"""
void sampleEmpty(const struct meo_string_sink *s) { (void)s; }
void sampleBuild(const struct meo_string_sink *s, struct meo_utf8_view input, int64_t mode) {
    void *ctx = s->context;
    if (!s->reserve(ctx, 0) || !s->append(ctx, NULL, 0)) return;
    if (!s->reserve(ctx, 1) || !s->append(ctx, input.bytes, input.length)) return;
    if (!s->reserve(ctx, 64) || !s->reserve(ctx, 1)) return;
    if (!s->scratch(ctx, 1, 1)) return;
    if (mode == 1) { s->scratch(ctx, SIZE_MAX, 2); return; }
    if (mode == 2) { s->reserve(ctx, SIZE_MAX); return; }
    if (mode == 3) { s->append(ctx, "\xc3", 1); return; }
    if (mode == 4) { s->append(ctx, NULL, 1); return; }
    if (mode == 7) { s->append(ctx, "\xed\xa0\x80", 3); return; }
    if (mode == 8) { s->append(ctx, "\xc0\x80", 2); return; }
    if (mode == 5) { s->append(ctx, "x", SIZE_MAX); return; }
    char *tmp = s->scratch(ctx, 32, sizeof(uint32_t));
    if (!tmp) return;
    tmp[0] = (char)0xc3;
    if (!s->append(ctx, tmp, 1)) return;
    tmp[0] = (char)0xa9;
    if (!s->append(ctx, tmp, 1)) return;
    if (mode == 6) s->append(ctx, "\0x", 2);
}
"""
CLIENT = '''exception Wrong {}
void main() {
    string textValue2 = p.build("猫", 0);
    if (p.empty() != "" || textValue2 != "猫é" ||
        p.build(textValue2, 0) != "猫éé" || p.build("", 6).byteLength() != 4) { throw Wrong(); }
}'''


def check(root, compiler, cc, sanitize):
    lib = package(root, "writer", API + """
extern "C" int64 sampleVersion();
public int64 version() { unsafe { return sampleVersion(); } }
""")
    (lib / "writer.h").write_text(NATIVE + "int64_t sampleVersion(void) { return 7; }\n")
    with (lib / "meo.toml").open("a") as f:
        f.write('[native]\nsource="writer.h"\n')
    app = package(root, "client", "import writer as p;\n" + CLIENT, ["writer"], "application")
    run(app, compiler, "update")
    run(app, run(app, compiler, "build", "--locked"))

    # A live unmarked native file still needs the declaration of the sink
    # when only its unrelated scalar function is reachable.
    other = package(root, "scalar", """import writer as p;
exception Wrong {}
void main() { if (p.version() != 7) { throw Wrong(); } }""", ["writer"], "application")
    run(other, compiler, "update")
    run(other, run(other, compiler, "build", "--locked"))

    header = TESTS.parent / "compiler/include/meo_string_sink.h"
    (root / "api.h").write_text(header.read_text() + "\n" + HEADER)
    (root / "api.c").write_text(NATIVE)
    (root / "linked.c").write_text('#include "api.h"\n' + NATIVE)
    shutil.copy2((TESTS / "memory/allocations/providers/allocation_probe.c"), root)
    source, output, exe = root / "main.meo", root / "program.c", root / "probe.exe"
    emit = [compiler, "--emit-c", "--c-header", root / "api.h", source, output]

    def compile_probe(sources, flags):
        if os.name == 'nt':
            build_windows_executable(compiler, exe, [*sources, '-lm'], root, extra_flags=flags)
        else:
            run(root, cc, '-std=c99', *flags, *sources, '-lm', '-o', exe)

    def compile_case(body):
        source.write_text(API.replace("public ", "") + body, encoding="utf-8")
        run(root, *emit)
        flags = ["-fsanitize=address", "-g"] if sanitize else []
        compile_probe(['allocation_probe.c'], ['-O2', '-DMEO_RUNTIME_VALIDATE', '-DMEO_COUNT_ATTEMPTS',
                                               '-DMEO_EXAMPLE_NATIVE_PROBE', *flags])

    compile_case(CLIENT.replace("p.", ""))
    run(root, exe, expected="")
    sweep_utf8_allocations(exe, root, "managed output and scratch")
    compile_probe(['program.c', 'linked.c'], ['-Werror'])
    run(root, exe, expected="")
    compile_case('''exception Wrong {}
exception Failed {}
int64 later() { throw Failed(); }
void main() {
    string oldValue = build("saved", 0);
    int64 modeValue = 1;
    while (modeValue <= 5) {
        if (modeValue != 3 && modeValue != 4) {
            try { oldValue = build("prefix", modeValue); throw Wrong(); }
            catch (OutOfMemoryException errorValue) {
                if (oldValue != "savedé") { throw Wrong(); }
            }
        }
        modeValue = modeValue + 1;
    }
    // Reuse the previous heap result as the input to its own replacement.
    oldValue = build(oldValue, 0);
    try { unsafe { oldValue = sampleBuild(build("abc", 0), later()); } }
    catch (Failed laterValue) {
        if (oldValue != "savedéé" || build("ok", 0) != "oké") { throw Wrong(); }
        return;
    }
    throw Wrong();
}''')
    run(root, exe, expected="")
    for mode in (3, 4, 7, 8):
        compile_case('void main() { build("prefix", %d); }' % mode)
        status, message = run_command([exe], root)
        assert status == 1 and message == "MEO invalid native UTF-8 string result", (status, message)
    source.write_text(API.replace('public ', '') + 'void main() {}')
    run(root, *emit)
    assert "meo_sink_open" not in output.read_text()
    source.write_text('extern "C" c_out string bad(c_inout int64 xValue); void main() {}')
    run(root, *emit, error="c_out string requires scalar")
    source.write_text(API.replace("public ", "") + "void main() { sampleEmpty(); }")
    run(root, *emit, error="requires an unsafe block")
    source.write_text(API.replace("public ", "") + "void main() { unsafe { sampleBuild(true, 0); } }")
    run(root, *emit, error="expected string")
    print("PASS independent package, UTF-8 validation, rollback, overflow and omission")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--cc", required=True, type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        check(Path(tmp), args.compiler.resolve(), args.cc.resolve(), args.sanitize)
