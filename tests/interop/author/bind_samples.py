"""Run the installed sample workflow with an explicitly selected development tool."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import subprocess
import tempfile
from unittest.mock import patch

from tests.interop.bindings import native_bind_tests as baseline
from tests.interop.bindings.native_author_tests import require


def first_difference(a, b, path=""):
    if isinstance(a,dict) and isinstance(b,dict):
        for key in sorted(set(a)|set(b)):
            if key not in a or key not in b:
                return path+"/"+key+" missing in "+("candidate" if key not in b else "reference")
            if a[key]!=b[key]:
                return first_difference(a[key],b[key],path+"/"+key)
    if isinstance(a,list) and isinstance(b,list):
        for i, (left,right) in enumerate(zip(a,b)):
            if left!=right:
                return first_difference(left,right,path+"/"+str(i))
    return path+" expected "+repr(a)[:100]+" received "+repr(b)[:100]


def exercise(compiler, binary, inputs, samples, discovery_only):
    with tempfile.TemporaryDirectory(prefix="author samples ") as temp:
        root = Path(temp).resolve()
        env = baseline.isolated(root)
        def invoke(exe, environment, cwd, *args, error=None, **extra):
            require(exe == binary,"unexpected author selection")
            p = subprocess.run([exe,"--compiler",compiler,*args],cwd=cwd,
                               env=dict(environment,**extra),capture_output=True,text=True,timeout=420)
            require(p.returncode == int(error is not None) and (not error or error in p.stderr),
                    (args[:3],p.returncode,p.stderr[-1000:]))
            require(not list(cwd.rglob(".stage-*")),"leftover staging area")
            return p.stdout.strip()
        with patch.object(baseline,"execute",invoke):
            for name in samples:
                print("Testing",name,flush=True)
                if discovery_only:
                    work = root / name
                    work.mkdir()
                    entry = invoke(binary,env,work,"sample",name,inputs/baseline.SAMPLES[name],"source")
                    source = work/"source"
                    actual = json.loads((source/"inspect.json").read_bytes())
                    choices = json.loads((source/"decisions.json").read_bytes())
                    expected = baseline.Review(compiler,source).generate(entry, symbols=list(choices["functions"]),version_file=name+"/VERSION")
                    for key in sorted(set(expected)|set(actual)):
                        if key not in ("tools","inspection") and expected[key]!=actual[key]:
                            print(first_difference(expected[key],actual[key],key),flush=True)
                    require(all(expected[k]==actual[k] for k in set(expected)|set(actual) if k not in ("tools","inspection")),name)
                    continue
                probe = None
                if name == "widgets":
                    from tests.interop.bindings.native_bind_matrix import tracked_author
                    probe = tracked_author(compiler,root)
                baseline.sample(compiler,binary,env,root/name,inputs,name,None,queue_probe=probe)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for name in ("compiler","candidate","inputs"):
        parser.add_argument("--"+name,type=Path,required=True)
    parser.add_argument("--sample",choices=list(baseline.SAMPLES),action="append")
    parser.add_argument("--discovery-only",action="store_true")
    args = parser.parse_args()
    exercise(args.compiler.resolve(),args.candidate.resolve(),args.inputs.resolve(),args.sample or baseline.SAMPLES,args.discovery_only)
