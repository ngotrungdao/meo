"""Check generated dependencies and measure a small cross-revision source baseline."""
import argparse
from pathlib import Path
import statistics
import subprocess
import tempfile
import time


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
        src, out, exe = (root / name for name in ("main.vo4", "main.c", "main.exe"))
        print("compiler bytes", args.compiler.stat().st_size)
        if not args.baseline and not args.legacy:
            src.write_text('import std.console { print }; import std.process as p; '
                           'void dormant() { print("hello".toUpper()); p.argumentCount(); dormant(); } '
                           'void main() {}')
            subprocess.run([args.compiler, "--emit-c", src, out], check=True)
            code = out.read_bytes()
            for symbol in (b"dormant", b"vo4ConsoleWrite(", b"vo4StreamPrefix(",
                           b"vo4ChildDrop(", b"vo4ProcessCount(", b"vo_string_to_upper("):
                if symbol in code:
                    raise RuntimeError(f"dead dependency emitted: {symbol}")
        for name, body, expected in [
            ("minimal", "", b""),
            ("list", "List<int64> s_items = new List<int64>(); s_items.add(7); print(s_items.count());", b"1"),
            ("case", 'print("abc".toUpper());', b"ABC"),
            ("task", "Task<int64> s_task = async { return 42; }; print(await s_task);", b"42"),
        ]:
            imports = "" if args.legacy or not expected else "import std.console { print }; "
            src.write_text(imports + "void main() { " + body + " }")
            samples = []
            for _ in range(6):
                start = time.perf_counter()
                subprocess.run([args.compiler, "--emit-c", src, out], check=True)
                samples.append(time.perf_counter() - start)
            code = out.read_bytes()
            if not args.baseline and not args.legacy:
                if (b"vo_string_to_upper(" in code) != (name == "case"):
                    raise RuntimeError(f"wrong case dependency for {name}")
                if b"vo_stream_wait(" in code:
                    raise RuntimeError(f"unused asynchronous support for {name}")
            start = time.perf_counter()
            subprocess.run([args.cc, "-std=c99", "-O2", out, "-lm", "-o", exe], check=True)
            build = time.perf_counter() - start
            if subprocess.check_output([exe], timeout=10).strip() != expected:
                raise RuntimeError(f"wrong output for {name}")
            if args.save_c:
                (args.save_c / f"{name}.c").write_bytes(code)
            print(name, len(code), exe.stat().st_size, round(statistics.median(samples[1:])*1000, 2),
                  round(build*1000, 2))


if __name__ == "__main__":
    main()
