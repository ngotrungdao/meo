#!/usr/bin/env python3
"""Probe malformed UTF-8 and U+0000 char4 parsing in the emitted runtime."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import atexit
import sys
import tempfile


ROOT = TESTS.parent
FIXTURES = ROOT / "tests"

from tests.support.test_support import install_windows_clang_probe_config, run_command


PROBE = r'''#define main meo_generated_program_main
#include "program.c"
#undef main

static int rejects(const unsigned char *bytes, size_t length) {
    uint8_t present = 1;
    uint32_t value = meo_text_try_parse_char4(
        (MeoTextSpan){(const char *)bytes, length}, &present);
    return !present && value == 0;
}

int main(void) {
    static const unsigned char bad_continuation[] = {0xc3, 0x28};
    static const unsigned char truncated[] = {0xf0, 0x9f, 0x98};
    static const unsigned char surrogate[] = {0xed, 0xa0, 0x80};
    static const unsigned char above_maximum[] = {0xf4, 0x90, 0x80, 0x80};
    static const unsigned char overlong[] = {0xc0, 0x80};
    static const unsigned char two_scalars[] = {'a', 'b'};
    static const unsigned char nul[] = {0};
    static const unsigned char supplementary[] = {0xf0, 0x9f, 0x98, 0x80};
    uint8_t present = 0;
    uint32_t value;
    if (!rejects(bad_continuation, sizeof bad_continuation) ||
        !rejects(truncated, sizeof truncated) ||
        !rejects(surrogate, sizeof surrogate) ||
        !rejects(above_maximum, sizeof above_maximum) ||
        !rejects(overlong, sizeof overlong) ||
        !rejects(two_scalars, sizeof two_scalars) ||
        !rejects(nul, 0))
        return 1;
    value = meo_text_try_parse_char4(
        (MeoTextSpan){(const char *)nul, sizeof nul}, &present);
    if (!present || value != 0)
        return 2;
    value = meo_text_try_parse_char4(
        (MeoTextSpan){(const char *)supplementary, sizeof supplementary}, &present);
    if (!present || value != UINT32_C(0x1f600))
        return 3;
    return 0;
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--sysroot", type=Path)
    args = parser.parse_args()
    if sys.platform == "win32":
        sysroot = args.sysroot or ROOT / "dist" / "mingw"
        atexit.register(install_windows_clang_probe_config(args.cc, sysroot))
    with tempfile.TemporaryDirectory(prefix="meo-char4-probe-") as directory:
        scratch = Path(directory)
        status, text = run_command(
            [args.compiler.resolve(), "--emit-c", FIXTURES / "language/text/runtime/char4_primitives.meo", "program.c"],
            scratch)
        if status:
            raise RuntimeError(f"Meo compilation failed: {text}")
        for invalid in (b"\xed\xa0\x80", b"\xf4\x90\x80\x80", b"\xc0\x80", b"\xf0\x9f"):
            source = scratch / "invalid-scalar.meo"
            source.write_bytes(b"void main() { char4 valueData = '" + invalid + b"'; }")
            status, diagnostic = run_command(
                [args.compiler.resolve(), "--emit-c", source, scratch / "rejected.c"], scratch)
            if status != 1 or "source must be valid UTF-8" not in diagnostic:
                raise RuntimeError(f"Invalid source scalar was not rejected: {diagnostic}")
        (scratch / "char4-probe.c").write_text(PROBE, encoding="utf-8")
        executable = scratch / "char4-probe.exe"
        status, text = run_command(
            [args.cc.resolve(), "-std=c99", "-o", executable, "char4-probe.c"], scratch)
        if status:
            raise RuntimeError(f"char4 runtime probe build failed: {text}")
        status, text = run_command([executable], scratch)
        if status or text:
            raise RuntimeError(f"char4 UTF-8 runtime probe failed ({status}): {text}")
    print("PASS char4 UTF-8 rejection and U+0000 parsing")


if __name__ == "__main__":
    main()
