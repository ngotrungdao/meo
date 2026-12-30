"""Probe a real sample command while allocations are persistently denied."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import os
import re
import subprocess
import tempfile

from tests.interop.bindings.native_author_tests import require
from tests.interop.bindings.native_bind_tests import SAMPLES


def exercise(compiler, probe, inputs, root):
    subprocess.run([compiler, "create", "cli", "consumer"], cwd=root, check=True)
    for action in ("build","run"):
        subprocess.run([compiler,action], cwd=root/"consumer", check=True)
    def sample(name, **extra):
        result = subprocess.run([probe,"--compiler",compiler,"sample","canvas",
                                 inputs / SAMPLES["canvas"],name],cwd=root,
                                capture_output=True,text=True,timeout=120,env=dict(os.environ,**extra))
        require(re.search(r"peak \d+ final 0\n",result.stderr),result.stderr[-500:])
        require(not list(root.glob(".stage-*")),("abandoned scratch",extra,result.stderr[-500:]))
        if extra:
            require(result.returncode==1 and "allocation failed" in result.stderr and
                    not (root/name).exists(),(extra,result.returncode,result.stderr[-500:]))
        else:
            require(result.returncode==0 and (root/name/"inspect.json").exists(),result.stderr[-500:])
            return int(re.search(r"allocation attempts (\d+)",result.stderr)[1])
    count = sample("original")
    for i in (1,count//2):
        sample("retry",MEO_DENY=str(i))
        sample("retry",MEO_DENY=str(i),MEO_REPEAT="repeat")
    sample("retry")
    print("PASS sample single and repeated denial with retry",count)


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    for key in ("compiler","probe","inputs"):
        parser.add_argument("--"+key,type=Path,required=True)
    args=parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="phase21 scratch ") as temp:
        exercise(args.compiler.resolve(),args.probe.resolve(),args.inputs.resolve(),Path(temp).resolve())
