"""Paired release timings. Keep separate from instrumentation and sanitizer runs."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
from statistics import median
import subprocess
import tempfile
from time import perf_counter_ns

from tests.interop.bindings.native_author_tests import require
from tests.interop.bindings.native_bind_tests import isolated
from tests.interop.author.bind_tests import fingerprint


def compare(compiler, binaries, folder):
    env = isolated(folder)
    subprocess.run([compiler, "create", "cli", "consumer"], cwd=folder, check=True, env=env)
    project = folder / "consumer"
    for action in ("build", "run"):
        subprocess.run([compiler, action], cwd=project, env=env, check=True)
    expected = {}
    times = {}
    for i in range(4):
        for exe in (binaries if i % 2 == 0 else reversed(binaries)):
            work = folder / str(i) / exe.name / str(binaries.index(exe))
            work.mkdir(parents=True)
            (work/"meter.h").write_bytes(b"int answer(void);\n")
            for command in (["--help"], ["generate-support","support.h","--prefix","Probe","--slots","2"],
                            ["inspect","meter.h","report.json","--symbols","answer"]):
                start = perf_counter_ns()
                result = subprocess.run([exe,"--compiler",compiler,*command],cwd=work,env=env,
                                        capture_output=True,timeout=180)
                duration = (perf_counter_ns()-start)/1e6
                require(result.returncode == 0, result.stderr[-500:])
                output = work / ("support.h" if command[0]=="generate-support" else "report.json")
                if command[0]=="--help":
                    output = work/"meter.h"
                record = (result.stdout,result.stderr,fingerprint(output))
                require(expected.setdefault(command[0],record)==record,command)
                if i:
                    times.setdefault(command[0],{}).setdefault(exe,[]).append(duration)
    for name, results in times.items():
        a,b = (median(results[exe]) for exe in binaries)
        print(name,json.dumps(dict(reference_ms=round(a,3),candidate_ms=round(b,3),
                                   change_percent=round(100*(b/a-1),1))),flush=True)
    print("author bytes",*(exe.stat().st_size for exe in binaries))


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    for key in ("compiler","reference","candidate"):
        parser.add_argument("--"+key,type=Path,required=True)
    args=parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="paired author ") as tmp:
        compare(args.compiler.resolve(),[args.reference.resolve(),args.candidate.resolve()],Path(tmp).resolve())
