"""Rehearse author packaging, extraction and explicit rollback inside a private installation."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

from tests.interop.bindings.native_bind_tests import control, isolated, require
from tests.interop.projects.native_bundle_tests import create_install
from tests.interop.bindings.native_generation_tests import tree
from tests.interop.author.bind_samples import exercise as samples
import build_bind
import release_archive as release


def invoke(binary, env, cwd, *args, error=None, **extra):
    result = subprocess.run([binary,*args], cwd=cwd, env=dict(env,**extra),
                            capture_output=True,text=True,timeout=420)
    require(result.returncode == int(error is not None) and (not error or error in result.stderr),
            (args,result.returncode,result.stderr[-500:]))
    return result.stdout.strip()


def exercise(compiler, reference, inputs, root):
    env = isolated(root)
    driver = create_install(compiler,root)
    author = driver.with_name("meo-bind"+compiler.suffix)
    shutil.copy2(reference,author)
    original = tree(driver.parent)
    old = root / "previous"
    control(driver,author,env,old)
    # Keep the entire original distribution intact while testing the candidate.
    staged = root / "candidate"
    staged.mkdir()
    fresh = create_install(driver,staged)
    tool = fresh.with_name(author.name)
    tool.unlink()
    pin = build_bind.build_candidate(tool,fresh)
    require(release.file_digest(tool)==pin,"published author changed")
    archive = root / release.filename(release.host())
    release.package(fresh.parent,archive,author_sha256=pin)
    destination = root/"unpacked"
    destination.mkdir()
    if zipfile.is_zipfile(archive):
        with zipfile.ZipFile(archive) as package:
            package.extractall(destination)
    else:
        with tarfile.open(archive) as package:
            package.extractall(destination,**({"filter":"data"} if hasattr(tarfile,"data_filter") else {}))
    candidate = destination / author.name
    current = destination / compiler.name
    release.check_author_install(destination,release.host(),pin)
    require(release.file_digest(current)==original[compiler.name],"compiler changed")
    control(current,candidate,env,root/"current",executor=invoke)
    command = ["generate","meter/meter.h","answer.meo","--review","approved.json"]
    before = tree(old)
    invoke(candidate,env,old,"--compiler",current,*command,error="tools")
    require(tree(old)==before,"old approval modified")
    if inputs:
        samples(current,candidate,inputs,["canvas","widgets","database"],False)
    # Rollback explicitly selects the previous installation, never a runtime fallback.
    require(tree(driver.parent)==original,"prior installation changed")
    invoke(author,env,old,"--compiler",driver,*command)
    (old/"client/meter/meter.c").write_bytes((old/"meter/meter.c").read_bytes())
    invoke(author,env,old,"--root",old/"client","--compiler",driver,"verify","reader","pin.json")
    require(tree(old/"published")=={k[10:]:v for k,v in before.items() if k.startswith("published/")},
            "previous release changed")
    require((old/"answer.meo").read_bytes()==(root/"current/answer.meo").read_bytes(),"declaration changed")
    require(invoke(driver,env,old/"client/reader","run")=="42","rollback consumer")
    print("PASS extracted distribution, incompatible review rejection and explicit rollback",flush=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--compiler",type=Path,required=True)
    parser.add_argument("--reference",type=Path,required=True)
    parser.add_argument("--inputs",type=Path)
    args=parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="phase21 distribution ") as temp:
        exercise(args.compiler.resolve(),args.reference.resolve(),
                 args.inputs.resolve() if args.inputs else None,Path(temp).resolve())
