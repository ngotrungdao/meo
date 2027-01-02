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
    own List<int64> items = new List<int64>();
    weak List<int64> itemsView = &items;
    int64 iValue = 0;
    while (iValue < 1024) {
        items.add(iValue % 512);
        iValue = iValue + 1;
    }
    """
    for method in ("contains", "indexOf", "lastIndexOf"):
        reverse = method == "lastIndexOf"
        boolean = method == "contains"
        if reverse:
            helper = """
            int64 locate(weak List<int64> itemsView, int64 targetValue) {
                int64 indexValue = itemsView?.count() ?? 0;
                while (indexValue > 0) {
                    indexValue = indexValue - 1;
                    if (itemsView?.[indexValue] == targetValue) { return indexValue; }
                }
                return -1;
            }
            """
        else:
            helper = f"""
            {"bool" if boolean else "int64"} locate(List<int64> itemsView, int64 targetValue) {{
                int64 indexValue = 0;
                for (int64 itemValue in itemsView) {{
                    if (itemValue == targetValue) {{ return {"true" if boolean else "indexValue"}; }}
                    indexValue = indexValue + 1;
                }}
                return {"false" if boolean else "-1"};
            }}
            """
        expected = 200 * (512 if boolean else sum(range(512)) + 512 * 512 * reverse - 1)
        for variant, prefix, call in [
            ("method", "", f"items.{method}(targetValue)"),
            ("helper", helper, "locate(itemsView, targetValue)"),
        ]:
            body = (f"if ({call}) {{ sumValue = sumValue + 1; }}" if boolean
                    else f"sumValue = sumValue + {call};")
            yield method, variant, prefix, setup, 102600, body, expected

    # Alternate live empty and populated lists so neither answer is constant.
    for variant, prefix, expr in [
        ("method", "", "ITEM.isEmpty()"),
        ("inline", "", "ITEM.count() == 0"),
        ("helper", "bool empty(weak List<int64> itemsView) { return (itemsView?.count() ?? -1) == 0; }",
         "empty(ITEM)"),
    ]:
        body = """if (targetValue == 0) {
            if (EMPTY) { sumValue = sumValue + 1; }
        } else {
            if (FULL) { sumValue = sumValue + 1; }
        }"""
        yield ("isEmpty", variant, prefix, setup + "own List<int64> emptyOwner = new List<int64>(); weak List<int64> emptyView = &emptyOwner;",
               5130000, body.replace("EMPTY", expr.replace("ITEM", "emptyView" if prefix else "emptyOwner")).replace(
                   "FULL", expr.replace("ITEM", "itemsView" if prefix else "items")), 10000)

    for kind in ("weak", "embed"):
        setup = f"""
        List<{kind} Item> items = new List<{kind} Item>();
        Item otherOwner = new Item();
        Item otherView = otherOwner;
        int64 iValue = 0;
        while (iValue < 1024) {{
            items.add({"otherView" if kind == "weak" else "new Item()"});
            iValue = iValue + 1;
        }}
        Item missingOwner = new Item();
        Item missingView = missingOwner;
        """
        yield ("identity", kind, "class Item {}", setup, 10000,
               "sumValue = sumValue + items.indexOf(missingView);", -10000)


MAIN = """
void main() {
    SETUP
    int64 sumValue = 0;
    iValue = 0;
    while (iValue < LIMIT) {
        int64 targetValue = iValue % 513;
        SEARCH
        iValue = iValue + 1;
    }
    print(sumValue);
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
