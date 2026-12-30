"""Check one ordinary package's compound native results and publication boundary."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import re
import tempfile

from tests.stdlib.packages.package_independence_tests import package, run
from tests.support.test_support import allocation_sites, run_command

HEADER = """#include <stdint.h>
int64_t readFrame(void *, int64_t);
"""
ADAPTER = """#include <stdint.h>
// Test-only frame: EOF, operation error, close error, count, payload.
int64_t readFrame(void *data, int64_t capacity) {
    if (capacity < 6) return -6;
    uint8_t *p = data;
    int mode = p[0];
    p[0] = mode == 1;
    p[1] = mode == 2 || mode == 4 ? 17 : 0;
    p[2] = mode == 3 || mode == 4 ? 23 : 0;
    p[3] = mode == 1 || mode == 8 ? 0 : mode == 5 ? 2 : 1;
    p[4] = 'A';
    p[5] = 'B'; // Must never appear in short reads.
    if (mode == 6) return capacity + 1;
    if (mode == 7) return 3;
    return p[3] ? 5 : 4;
}
"""
API = """
extern "C" int64 readFrame(nativebuffer v_data, int64 v_capacity);
public exception ReadError { int64 v_primary; int64 v_secondary; }
public string? read(int64 v_mode) {
    NativeBuffer s_frame = new NativeBuffer(6);
    s_frame[0] = v_mode;
    int64 v_size = 0;
    unsafe { v_size = readFrame(s_frame, s_frame.count()); }
    if (v_size < 4 || v_size > s_frame.count()) { throw ReadError(-1, 0); }
    int64 v_count = s_frame[3];
    if (v_count != v_size - 4 || s_frame[0] > 1 || (s_frame[0] == 1 && v_count != 0)) {
        throw ReadError(-1, 0);
    }
    if (s_frame[1] != 0 || s_frame[2] != 0) {
        throw ReadError(s_frame[1], s_frame[2]);
    }
    if (s_frame[0] == 1) { return null; }
    return s_frame.readUtf8(4, v_count);
}
"""
CLIENT = """
void check(int64 v_mode) {
    string? v_previous = "old";
    try { v_previous = frames.read(v_mode); }
    catch (frames.ReadError v_error) {
        print(v_error.v_primary);
        print(v_error.v_secondary);
    }
    print(v_previous ?? "EOF");
}
void main() {
    int64 v_i = 0;
    while (v_i < 9) { check(v_i); v_i = v_i + 1; }
    print("done");
}
"""
EXPECTED = "A\nEOF\n17\n0\nold\n0\n23\nold\n17\n23\nold\n" + "-1\n0\nold\n" * 3 + "\ndone"


def check(root, compiler, cc):
    lib = package(root, "frames", API)
    (lib / "native").mkdir()
    (lib / "native/frame.h").write_text(ADAPTER)
    with (lib / "meo.toml").open("a") as manifest:
        manifest.write('\n[native]\nsource="native/frame.h"\n')
    imports = "import std.console { print };\n"
    app = package(root, "client", imports + "import frames as frames;\n" + CLIENT,
                  ["frames"], "application")
    run(app, compiler, "update")
    run(app, run(app, compiler, "build", "--locked"), expected=EXPECTED)

    # Reuse the wrapper in the instrumented standalone translation unit.
    (root / "api.h").write_text(HEADER)
    (root / "api.c").write_text(ADAPTER)
    source = root / "main.meo"
    source.write_text(imports + API.replace("public ", "") + CLIENT.replace("frames.", ""))
    run(root, compiler, "--emit-c", "--c-header", root / "api.h", source, root / "program.c")
    probe = root / "probe.exe"
    run(root, cc, "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
        "-DMEO_EXAMPLE_NATIVE_PROBE", "-I", root,
        (TESTS / "memory/allocations/providers/allocation_probe.c").resolve(), "-o", probe)
    run(root, probe, expected=EXPECTED)
    sites = allocation_sites(probe, root)
    for site in sites:
        for mode in ("once", "repeat"):
            status, text = run_command([probe, site, mode], root)
            if status != 1 or not re.search(r"MEO ([a-z ]+ allocation|exception storage|weak handle acquisition) failed", text):
                raise AssertionError((site, mode, status, text))
    print(f"PASS native results and failed replacements, {len(sites)} allocation sites twice")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="native results ") as tmp:
        check(Path(tmp), args.compiler.resolve(), args.cc.resolve())
