"""Compare collection methods with ordinary Meo and isolate identity costs."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import statistics
import subprocess
import tempfile
import time


def programs():
    # Two copies of each key, plus a miss, distinguish first and last matches.
    setup = """
    List<int64> s_items = new List<int64>();
    List<int64> w_items = s_items;
    int64 v_i = 0;
    while (v_i < 1024) {
        s_items.add(v_i % 512);
        v_i = v_i + 1;
    }
    """
    for method in ("contains", "indexOf", "lastIndexOf"):
        reverse = method == "lastIndexOf"
        boolean = method == "contains"
        if reverse:
            helper = """
            int64 locate(List<int64> w_items, int64 v_target) {
                int64 v_index = w_items?.count() ?? 0;
                while (v_index > 0) {
                    v_index = v_index - 1;
                    if (w_items?.[v_index] == v_target) { return v_index; }
                }
                return -1;
            }
            """
        else:
            helper = f"""
            {"bool" if boolean else "int64"} locate(List<int64> w_items, int64 v_target) {{
                int64 v_index = 0;
                for (int64 v_item in w_items) {{
                    if (v_item == v_target) {{ return {"true" if boolean else "v_index"}; }}
                    v_index = v_index + 1;
                }}
                return {"false" if boolean else "-1"};
            }}
            """
        expected = 200 * (512 if boolean else sum(range(512)) + 512 * 512 * reverse - 1)
        for variant, prefix, call in [
            ("method", "", f"s_items.{method}(v_target)"),
            ("helper", helper, "locate(w_items, v_target)"),
        ]:
            body = (f"if ({call}) {{ v_sum = v_sum + 1; }}" if boolean
                    else f"v_sum = v_sum + {call};")
            yield method, variant, prefix, setup, 102600, body, expected

    # Alternate live empty and populated lists so neither answer is constant.
    for variant, prefix, expr in [
        ("method", "", "ITEM.isEmpty()"),
        ("inline", "", "ITEM.count() == 0"),
        ("helper", "bool empty(List<int64> w_items) { return (w_items?.count() ?? -1) == 0; }",
         "empty(ITEM)"),
    ]:
        body = """if (v_target == 0) {
            if (EMPTY) { v_sum = v_sum + 1; }
        } else {
            if (FULL) { v_sum = v_sum + 1; }
        }"""
        yield ("isEmpty", variant, prefix, setup + "List<int64> s_empty = new List<int64>(); List<int64> w_empty = s_empty;",
               5130000, body.replace("EMPTY", expr.replace("ITEM", "w_empty" if prefix else "s_empty")).replace(
                   "FULL", expr.replace("ITEM", "w_items" if prefix else "s_items")), 10000)

    for kind in ("weak", "embed"):
        setup = f"""
        List<{kind} Item> s_items = new List<{kind} Item>();
        Item s_other = new Item();
        Item w_other = s_other;
        int64 v_i = 0;
        while (v_i < 1024) {{
            s_items.add({"w_other" if kind == "weak" else "new Item()"});
            v_i = v_i + 1;
        }}
        Item s_missing = new Item();
        Item w_missing = s_missing;
        """
        yield ("identity", kind, "class Item {}", setup, 10000,
               "v_sum = v_sum + s_items.indexOf(w_missing);", -10000)


MAIN = """
void main() {
    SETUP
    int64 v_sum = 0;
    v_i = 0;
    while (v_i < LIMIT) {
        int64 v_target = v_i % 513;
        SEARCH
        v_i = v_i + 1;
    }
    print(v_sum);
}
"""


def allocations(compiler, cc, root, program, limit, expected):
    # Count one full key cycle separately from the timed executable.
    iterations = 513 if limit % 513 == 0 else 100
    source = root / "probe.meo"
    source.write_text(program.replace("LIMIT", str(iterations)))
    subprocess.run([compiler, "--emit-c", source, root / "program.c"], check=True)
    probe = TESTS / "memory/allocations/providers/allocation_probe.c"
    exe = root / "probe.exe"
    subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
                    "-I", root, probe, "-lm", "-o", exe], check=True)
    run = subprocess.run([exe, "count"], capture_output=True, check=True, timeout=30)
    if run.stdout.strip() != str(expected * iterations // limit).encode():
        raise RuntimeError(f"Wrong probe checksum: {run.stdout!r}")
    label, _, number = run.stderr.decode().strip().rpartition(" ")
    if label != "allocation attempts":
        raise RuntimeError(run.stderr)
    return int(number)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        source = root / "search.meo"
        output = root / "search.c"
        for method, variant, helper, setup, limit, body, expected in programs():
            name = f"{method}/{variant}"
            program = "import std.console { print };\n" + helper + MAIN.replace("SETUP", setup).replace("SEARCH", body)
            source.write_text(program.replace("LIMIT", str(limit)))
            subprocess.run([args.compiler, "--emit-c", source, output], check=True)
            exe = root / "search.exe"
            subprocess.run([args.cc, "-std=c99", "-O2", output, "-o", exe, "-lm"], check=True)
            times = []
            for _ in range(6):
                start = time.perf_counter()
                result = subprocess.check_output([exe], timeout=30)
                times.append(time.perf_counter() - start)
                if result.strip() != str(expected).encode():
                    raise RuntimeError(f"Wrong search checksum for {name}: {result!r}")
            attempts = allocations(args.compiler, args.cc, root, program, limit, expected)
            print("PASS", name, output.stat().st_size, "C bytes,",
                  round(statistics.median(times[1:]) * 1000, 2), "ms,", attempts, "attempts", flush=True)


if __name__ == "__main__":
    main()
