"""Compare an intrinsic search with an ordinary Vo4 helper on live integer lists."""
import argparse
from pathlib import Path
import statistics
import subprocess
import tempfile
import time


HELPER = """
int64 locate(List<int64> w_items, int64 v_target) {
    int64 v_index = 0;
    for (int64 v_item in w_items) {
        if (v_item == v_target) { return v_index; }
        v_index = v_index + 1;
    }
    return -1;
}
"""
MAIN = """
void main() {
    List<int64> s_items = new List<int64>();
    int64 v_i = 0;
    while (v_i < 1024) {
        s_items.add(v_i);
        v_i = v_i + 1;
    }
    int64 v_sum = 0;
    v_i = 0;
    while (v_i < 102500) {
        int64 v_target = v_i % 1025;
        v_sum = v_sum + SEARCH;
        v_i = v_i + 1;
    }
    print(v_sum);
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        source = root / "search.vo4"
        output = root / "search.c"
        for name, helper, call in [
            ("intrinsic", "", "s_items.indexOf(v_target)"),
            ("iteration", HELPER, "locate(s_items, v_target)"),
        ]:
            source.write_text("import std.console { print };\n" + helper + MAIN.replace("SEARCH", call))
            subprocess.run([args.compiler, "--emit-c", source, output], check=True)
            exe = root / "search.exe"
            subprocess.run([args.cc, "-std=c99", "-O2", output, "-o", exe, "-lm"], check=True)
            times = []
            for _ in range(6):
                start = time.perf_counter()
                result = subprocess.check_output([exe], timeout=30)
                times.append(time.perf_counter() - start)
                if result.strip() != str(100 * (sum(range(1024)) - 1)).encode():
                    raise RuntimeError(f"Wrong search checksum for {name}: {result!r}")
            print(name, output.stat().st_size, "C bytes,", round(statistics.median(times[1:]) * 1000, 2), "ms")


if __name__ == "__main__":
    main()
