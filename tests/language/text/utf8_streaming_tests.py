#!/usr/bin/env python3
"""Exercise streaming UTF-8 conversion, ownership, and allocation failures."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.compiler import probe_command
from tests.support.paths import input_path

import argparse
import tempfile

from tests.support.test_support import run_command, sweep_utf8_allocations


FIXTURES = TESTS


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--asan", action="store_true")
    args = parser.parse_args()
    flags = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"] if args.asan else []
    compiler = args.compiler.resolve()
    cc = probe_command(compiler, args.cc)

    with tempfile.TemporaryDirectory(prefix="utf8-streaming-tests-") as directory:
        root = Path(directory)
        source = root / "app" / "main.meo"
        source.parent.mkdir()
        generated = root / "program.c"
        probe = root / "probe.exe"

        def build(program, defines=()):
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, generated], root)
            if status:
                raise RuntimeError(f"UTF-8 compilation failed: {text}")
            status, text = run_command(
                [*cc, "-std=c99", *flags, "-DMEO_RUNTIME_VALIDATE", *defines, "-I", root,
                 "-o", probe, FIXTURES / "memory/allocations/providers/allocation_probe.c"], root
            )
            if status:
                raise RuntimeError(f"UTF-8 probe build failed: {text}")

        def expect(program, expected, message, defines=()):
            build(program, defines)
            status, text = run_command([probe], root)
            if status or text != expected:
                raise RuntimeError(f"{message}: {status} {text}")

        expect((FIXTURES / "language/text/runtime/utf8_streaming.meo").read_text(encoding="utf-8"),
               "\n".join(["true"] * 11), "UTF-8 behavior or cleanup failed")

        expect((FIXTURES / "language/text/runtime/text_utf8.meo").read_text(encoding="utf-8"),
               "\n".join(["true"] * 5), "Shared UTF-8 encoding or decoding failed",
               ["-DMEO_COUNT_ATTEMPTS"])
        sweep_utf8_allocations(probe, root, "std.text conversion and rollback")

        expect((FIXTURES / "language/text/runtime/utf8_counted.meo").read_text(encoding="utf-8"),
               "\n".join(["true"] * 8), "Counted UTF-8 range or lifetime failure",
               ["-DMEO_COUNT_ATTEMPTS"])

        sweep_utf8_allocations(probe, root, "counted UTF-8")

        code = generated.read_text(encoding="utf-8")
        if code.count("static int64_t meoStreamPrefix(") != 1 or "MeoUtf8Decoder" in code:
            raise RuntimeError("Expected one package adapter and no intrinsic decoder")
        for fixture, expected in (
            ("string_primitives_probe.c", "PASS string primitives, ownership, aliasing and rollback"),
            ("utf8_streaming_probe.c", "PASS streaming UTF-8 validation against whole-string validator"),
        ):
            status, text = run_command(
                [*cc, "-std=c99", *flags, "-I", root, "-o", probe, input_path(fixture)], root
            )
            if status:
                raise RuntimeError(f"{fixture} build failed: {text}")
            status, text = run_command([probe], root)
            if status or text != expected:
                raise RuntimeError(f"{fixture} failed: {status} {text}")
            print(text)

        build("""\
module app; import std.console { print }; import std.native as native;
void main() {
    own native.Utf8Decoder decoder = new native.Utf8Decoder();
    own NativeBuffer buffer = new NativeBuffer(3);
    weak NativeBuffer bufferView = buffer;
    buffer[0] = 226; buffer[1] = 65; buffer[2] = 172;
    decoder.decode(bufferView, 0, 1);
    try { decoder.decode(bufferView, 1, 1); }
    catch (native.NativeStringError errorValue) { print(errorValue.reasonValue); }
    buffer[1] = 130;
    print(decoder.decode(bufferView, 1, 2).byteLength());
    decoder.finish();
}
""", ["-DMEO_COUNT_ATTEMPTS"])
        diagnostics = sweep_utf8_allocations(probe, root, "streaming conversion and cleanup")
        if not {"string allocation", "exception storage", "weak handle acquisition"} <= diagnostics:
            raise RuntimeError(f"Missing streaming failure paths: {diagnostics}")

        expect("""\
module app; import std.console { print }; import std.native as native;
void main() {
    own native.Utf8Decoder decoder = new native.Utf8Decoder();
    own NativeBuffer buffer = new NativeBuffer(3);
    weak NativeBuffer bufferView = buffer;
    buffer[0] = 226; buffer[1] = 130; buffer[2] = 172;
    int64 indexValue = 0;
    while (indexValue < 10000) {
        decoder.decode(bufferView, 0, 1);
        decoder.decode(bufferView, 1, 2);
        indexValue = indexValue + 1;
    }
    decoder.finish();
    print(indexValue == 10000);
}
""", "true", "UTF-8 bounded-memory probe failed", ["-DUTF8_STREAM_BOUND_PROBE"])
        print("PASS streaming UTF-8 bounded memory")

        expect((FIXTURES / "language/text/runtime/utf8_split.meo").read_text(encoding="utf-8"), "",
               "Split scalar staging, error offset or retry failed",
               ["-DUTF8_SPLIT_PROBE", "-DMEO_COUNT_ATTEMPTS"])
        sweep_utf8_allocations(probe, root, "split scalar, retry and four-byte staging")

        expect("""\
module app; import std.console { print };
class Item {}
class Helper<T : object> {
    static int64 encode<U : value>(U valueData) {
        own NativeBuffer buffer = new NativeBuffer(3);
        return buffer.writeUtf8("ok", 0, 0);
    }
}
void main() { print(Helper<Item>.encode(1) == 2); }
""", "true", "UTF-8 conversion inside a generic static method failed")
        print("PASS UTF-8 conversion in generic static methods")

        # No explicit provider or console import to mask implicit discovery.
        expect("""module app;
string read<T : value>(const weak NativeBuffer bView, T tagValue) { return bView.readUtf8(0, 0); }
void main() { own NativeBuffer bOwner = new NativeBuffer(0); weak NativeBuffer ref_b = bOwner; read(ref_b, 1); }
""", "", "Implicit generic counted conversion failed")
        for arguments in ("", "0", "0, 0, 0", "offsetValue = 0, lengthValue = 0"):
            source.write_text("module app; void main() { own NativeBuffer bOwner = new NativeBuffer(1); "
                              "bOwner.readUtf8(" + arguments + "); }")
            status, text = run_command([compiler, "--emit-c", source, generated], root)
            error = "'readUtf8' does not accept named arguments" if "=" in arguments else "NativeBuffer.readUtf8 expects"
            if status != 1 or error not in text:
                raise RuntimeError(f"Invalid readUtf8 arguments {arguments}: {text}")

        if "meoStream" in generated.read_text(encoding="utf-8"):
            raise RuntimeError("Implicit conversion pulled in the streaming adapter")

        expect("""module app;
import std.native as n;
import builtin.native as legacy;
import std.console { print };
class Reader {
    embed n.Utf8Decoder decoderChild;
    constructor() { this.decoderChild = new n.Utf8Decoder(); }
}
bool expired<T : object>(weak T itemView) { return itemView == null; }
void main() {
    weak legacy.Utf8Decoder decoderView;
    own NativeBuffer inputOwner = new NativeBuffer(2);
    weak NativeBuffer inputView = inputOwner;
    inputOwner[0] = 194;
    inputOwner[1] = 162;
    {
        own Reader readerOwner = new Reader();
        decoderView = &readerOwner.decoderChild;
        decoderView?.decode(inputView, 0, 1);
        inputOwner[0] = 0;
        print((decoderView?.decode(inputView, 1, 1) ?? "").byteLength());
        decoderView?.finish();
    }
    print(expired<n.Utf8Decoder>(decoderView));
}
""", "2\ntrue", "Embedded decoder lifetime or copied pending bytes failed", ["-DMEO_COUNT_ATTEMPTS"])
        sweep_utf8_allocations(probe, root, "embedded decoder and weak expiry")
        for body, diagnostic in (
            ("void bad(own n.Utf8Decoder badOwner) {} void main() {}", "ordinary parameters require values or weak references"),
            ("class Bad { own n.Utf8Decoder badOwner; } void main() {}", "own requires a local or static root"),
            ("void main() { own n.Utf8Decoder dOwner = new n.Utf8Decoder(); dOwner._count = dOwner._count; }", "field '_count' is private"),
        ):
            source.write_text("module app; import std.native as n; " + body, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, generated], root)
            if status != 1 or diagnostic not in text:
                raise RuntimeError(f"Invalid decoder ownership was not rejected: {text}")
        print("PASS embedded ownership, weak expiry, generic use and private state")


if __name__ == "__main__":
    main()
