"""Phase 9.6D. Only use disposable copies of the four matched installations."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import os
import statistics
import shutil
import subprocess
import tempfile
from tests.interop.bindings.check_scalar_bindings import FIXTURES, measure, emit
from tests.runtime.cases.run_runtime_cases import audit_allocations


def recheck(tools, cc, root):
    for case in ("phase96_scalar", "phase96_templates", "list_join"):
        expected = None
        for rev, tool in enumerate(tools, 39):
            print("revision", rev, flush=True)
            value = measure(tool, cc, tool.parent, case)
            if expected is None:
                expected = value
            assert value == expected, (case, rev)


# Use the same checked size prepass for the builder and the direct sink.
PREFLIGHT = """    size_t total = 0;
    for (size_t i = 0; i < count; ++i) {
        size_t n = meo_string_list_at(view, i).length;
        if (i) {
            if (separator.length >= SIZE_MAX - total) { meo_text_fail(NULL); return; }
            total += separator.length;
        }
        if (n >= SIZE_MAX - total) { meo_text_fail(NULL); return; }
        total += n;
    }
"""


def variant(source, name):
    if name == "42":
        return source
    marker = "    size_t count = meo_string_list_count(view);\n"
    assert source.count(marker) == 1
    if name == "reserve":
        return source.replace(marker, marker + PREFLIGHT +
                              "    if (!out->reserve(out->context, total)) return;\n")
    builder = (FIXTURES / "compiler/analysis/providers/phase96_builder.h").read_text(encoding="utf-8")
    begin = source.index(marker) + len(marker)
    end = source.index("\n}", begin)
    setup = PREFLIGHT if name == "exact" else ""
    setup += "    TrialBuilder builder;\n    trial_start(&builder);\n"
    if name == "exact":
        setup += "    if (!trial_reserve(&builder, total)) goto failed;\n"
    return builder + source[:begin] + setup + """    for (size_t i = 0; i < count; ++i) {
        if (i && !trial_append(&builder, separator.bytes, separator.length)) goto failed;
        MeoTextSpan item = meo_string_list_at(view, i);
        if (!trial_append(&builder, item.bytes, item.length)) goto failed;
    }
    trial_finish(&builder, out);
    return;
failed:
    trial_discard(&builder);
    meo_text_fail(NULL);""" + source[end:]


def sweep(tool, cc, label):
    root = tool.parent
    for case in ("phase96_build", "phase96_join"):
        emit(tool, FIXTURES / (case + ".meo"), root / "program.c")
        exe = root / "fault.exe"
        subprocess.run([cc, "-std=c99", "-DMEO_COUNT_ATTEMPTS", "-DMEO_RUNTIME_VALIDATE",
                        "-I", root, FIXTURES / "memory/allocations/providers/allocation_probe.c", "-lm", "-o", exe], check=True)

        def run(*args):
            result = subprocess.run([exe, *map(str, args)], stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, text=True, timeout=20)
            return result.returncode, result.stdout.strip()

        audit_allocations(label + " " + case, run, "")


def profile(tools, cc, out, sanitize):
    header = tools[-1].parent / "stdlib/text/native/join.h"
    original = header.read_text(encoding="utf-8")
    for name in ("39", "42", "reserve", "exact", "grow"):
        tool = tools[0] if name == "39" else tools[-1]
        root = tool.parent
        if name != "39":
            header.write_text(variant(original, name), encoding="utf-8")
        emit(tool, FIXTURES / "language/expressions/runtime/phase96_build.meo", root / "program.c")
        flags = ["-DTRIAL"] if name in ("grow", "exact") else []
        if name not in ("39", "42"):
            flags.append("-DJOIN_ONLY")
        exe = root / "bench.exe"
        samples = {}
        for mode in (["sanitize"] if sanitize else ["ledger", "timing"]):
            options = {"ledger": ["-DLEDGER", "-DMEO_RUNTIME_VALIDATE"],
                       "timing": ["-O2"],
                       "sanitize": ["-O1", "-g", "-fno-omit-frame-pointer", "-DMEO_RUNTIME_VALIDATE",
                                    "-fsanitize=address,undefined"]}[mode]
            subprocess.run([cc, "-std=c99", "-I", root, *flags, *options,
                            FIXTURES / "compiler/analysis/providers/phase96_profile.c", "-lm", "-o", exe], check=True)
            env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1",
                       UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")
            report = subprocess.check_output([exe], env=env, text=True, timeout=120)
            (out / f"{name}-{mode}.txt").write_text(report, encoding="utf-8")
            for row in report.splitlines():
                tag, op, kind, *numbers = row.split()
                key = (op, kind)
                if tag == "data":
                    samples[key] = (numbers, [])
                elif not sanitize:
                    samples[key][1].append(float(numbers[0]))
        for (op, kind), (data, times) in samples.items():
            assert len(times) == 5
            print("PASS", name, op, kind, *data, statistics.median(times), flush=True)
        if sanitize:
            print("PASS sanitizers", name, flush=True)
        else:
            sweep(tool, cc, name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("sizes", "profile", "sanitize"))
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--compilers", type=Path, nargs=4, required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        tools = []
        for rev, original in enumerate(args.compilers, 39):
            dest = root / str(rev)
            dest.mkdir()
            tools.append(Path(shutil.copy2(original, dest)))
            shutil.copytree(original.parent / "stdlib", dest / "stdlib")
        if args.mode == "sizes":
            recheck(tools, args.cc.resolve(), root)
        else:
            profile(tools, args.cc.resolve(), args.out.resolve(), args.mode == "sanitize")


if __name__ == "__main__":
    main()
