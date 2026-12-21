#!/usr/bin/env python3
"""Exercise streaming UTF-8 conversion, ownership, and allocation failures."""

import argparse
from pathlib import Path
import re
import tempfile

from test_support import run_command


FIXTURES = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()

    with tempfile.TemporaryDirectory(prefix="utf8-streaming-tests-") as directory:
        root = Path(directory)
        source = root / "app" / "main.vo4"
        source.parent.mkdir()
        generated = root / "program.c"
        probe = root / "probe.exe"

        def build(program, defines=()):
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, generated], root)
            if status:
                raise RuntimeError(f"UTF-8 compilation failed: {text}")
            status, text = run_command(
                [cc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", *defines, "-I", root,
                 "-o", probe, FIXTURES / "allocation_probe.c"], root
            )
            if status:
                raise RuntimeError(f"UTF-8 probe build failed: {text}")

        def expect(program, expected, message, defines=()):
            build(program, defines)
            status, text = run_command([probe], root)
            if status or text != expected:
                raise RuntimeError(f"{message}: {status} {text}")

        expect((FIXTURES / "utf8_streaming.vo4").read_text(encoding="utf-8"),
               "\n".join(["true"] * 11), "UTF-8 behavior or cleanup failed")

        validation = root / "validation-probe.exe"
        status, text = run_command(
            [cc, "-std=c99", "-I", root, "-o", validation, FIXTURES / "utf8_streaming_probe.c"], root
        )
        if status:
            raise RuntimeError(f"UTF-8 validation probe build failed: {text}")
        status, text = run_command([validation], root)
        if status or text != "PASS streaming UTF-8 validation against whole-string validator":
            raise RuntimeError(f"UTF-8 validation probe failed: {status} {text}")
        print(text)

        build("""\
module app; import std.console { print }; import builtin.native as native;
void main() {
    native.Utf8Decoder s_decoder = new native.Utf8Decoder();
    NativeBuffer s_buffer = new NativeBuffer(3);
    s_buffer[0] = 226; s_buffer[1] = 65; s_buffer[2] = 172;
    s_decoder.decode(s_buffer, 0, 1);
    try { s_decoder.decode(s_buffer, 1, 1); }
    catch (native.NativeStringError v_error) { print(v_error.v_reason); }
    s_buffer[1] = 130;
    print(s_decoder.decode(s_buffer, 1, 2).byteLength());
    s_decoder.finish();
}
""")
        seen_string = seen_exception = False
        for failure in range(1, 65):
            status, text = run_command([probe, failure], root)
            if status == 0 and text == "utf8\n3":
                break
            if status != 1 or not re.search(r"VO4 (.*allocation|exception storage) failed", text):
                raise RuntimeError(f"UTF-8 allocation failure {failure} leaked or failed incorrectly: {status} {text}")
            seen_string |= "string allocation failed" in text
            seen_exception |= "exception storage failed" in text
        else:
            raise RuntimeError("UTF-8 allocation sweep did not reach success")
        if not seen_string or not seen_exception:
            raise RuntimeError("UTF-8 allocation sweep did not exercise string and exception allocation failures")
        print(f"PASS streaming UTF-8 conversion and cleanup ({failure - 1} allocation failures)")

        expect("""\
module app; import std.console { print }; import builtin.native as native;
void main() {
    native.Utf8Decoder s_decoder = new native.Utf8Decoder();
    NativeBuffer s_buffer = new NativeBuffer(3);
    s_buffer[0] = 226; s_buffer[1] = 130; s_buffer[2] = 172;
    int64 v_index = 0;
    while (v_index < 10000) {
        s_decoder.decode(s_buffer, 0, 1);
        s_decoder.decode(s_buffer, 1, 2);
        v_index = v_index + 1;
    }
    s_decoder.finish();
    print(v_index == 10000);
}
""", "true", "UTF-8 bounded-memory probe failed", ["-DUTF8_STREAM_BOUND_PROBE"])
        print("PASS streaming UTF-8 bounded memory")

        expect("""\
module app; import std.console { print };
class Item {}
class Helper<T : object> {
    static int64 encode<U : value>(U v_value) {
        NativeBuffer s_buffer = new NativeBuffer(3);
        return s_buffer.writeUtf8("ok", 0, 0);
    }
}
void main() { print(Helper<Item>.encode(1) == 2); }
""", "true", "UTF-8 conversion inside a generic static method failed")
        print("PASS UTF-8 conversion in generic static methods")

        for program in (
            "module app; import builtin.native as n; void main() { n.Utf8Decoder w_bad; }",
            "module app; import builtin.native as n; void bad(n.Utf8Decoder s_bad) {} void main() {}",
            "module app; import builtin.native as n; class Bad { n.Utf8Decoder s_bad; } void main() {}",
        ):
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, generated], root)
            if status == 0 or "strong local" not in text:
                raise RuntimeError(f"Invalid decoder ownership was not rejected: {text}")
        print("PASS UTF-8 decoder ownership restrictions")


if __name__ == "__main__":
    main()
