"""Account managed cleanup in the actual Meo-written shared package executable."""
import argparse
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT))
from tests.support.compiler import toolchain
def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument("--compiler",required=True,type=Path);args=parser.parse_args()
    compiler=args.compiler.resolve();cc=toolchain(compiler);parent=ROOT/"dist/shared-package-memory" if os.name=="nt" else Path(tempfile.gettempdir())/"shared-package-memory"
    parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=parent) as directory:
        root=Path(directory);env=os.environ.copy()
        def invoke(argv,cwd=root):
            result=subprocess.run(list(map(str,argv)),cwd=cwd,env=env,capture_output=True,timeout=180)
            if result.returncode:raise RuntimeError((argv,result.returncode,result.stdout,result.stderr))
            return result
        shutil.copytree(ROOT/"tools/packages/src",root/"src")
        shutil.copytree(ROOT/"tools/packages/host/src/packagehost",root/"src/packagehost")
        obj=root/"host.o";invoke([*cc,"-std=c99","-c",ROOT/"tools/packages/tests/host_exports.c","-o",obj])
        ar=compiler.parent/"llvm/bin/llvm-ar.exe" if os.name=="nt" else Path(shutil.which("llvm-ar") or "/usr/bin/ar")
        archive=root/"host.a";invoke([ar,"rcs",archive,obj])
        invoke([compiler,"--emit-c","--c-header",ROOT/"tools/packages/tests/host_api.h","--native-lib",archive,root/"src/pkg/main.meo",root/"program.c"])
        runtime=root/("runtime.exe" if os.name=="nt" else "runtime")
        invoke([*cc,"-O1","-std=c99","-DMEO_RUNTIME_VALIDATE","-DMEO_AUTHOR_MATRIX","-DMEO_TRACK_REALLOC","-DMEO_COUNT_ATTEMPTS","-DMEO_REPORT_LIVE_BYTES","-DMEO_AUTHOR_PROBE","-DPROCESS_ARGUMENT_PROBE","-I",root,ROOT/"tests/memory/allocations/providers/allocation_probe.c",obj,"-lm","-o",runtime])
        invoke([compiler,"create","cli","app"])
        project=root/"app"
        env["MEO_PACKAGE_CACHE"]=str(root/"cache")
        repository=root/"repository";repository.mkdir()
        invoke([compiler,"create","package","helpers"],repository)
        git=["git","-c","core.hooksPath=","-c","commit.gpgSign=false"]
        invoke([*git,"init","--template="],repository)
        invoke([*git,"add","."],repository)
        invoke([*git,"-c","user.name=Meo Fixture","-c","user.email=fixture@example.invalid","commit","-m","sources"],repository)
        invoke([*git,"tag","v1"],repository)
        url="https://packages.invalid/memory-fixture"
        config=root/"gitconfig"
        invoke([*git,"config","--file",config,"url."+repository.as_uri()+".insteadOf",url])
        env["GIT_CONFIG_GLOBAL"]=str(config)
        for argv,expected in [(["--compiler",str(compiler),"help"],0),(["--compiler",str(compiler),"get","--locked","--offline"],1),(["--compiler",str(compiler),"get"],0),(["--compiler",str(compiler),"add","helpers","--git",url,"--tag","v1","--subdir","helpers"],0),(["--compiler",str(compiler),"get","--locked","--offline"],0),(["--compiler",str(compiler),"add","missing","--git",url,"--tag","v1","--subdir","missing"],1),(["--compiler",str(compiler),"verify"],0),(["--compiler",str(compiler),"vendor"],0),(["--compiler",str(compiler),"gc"],0),(["--compiler",str(compiler),"add","bad","--git","https://user:secret@invalid/repo","--tag","v1"],1)]:
            env["MEO_DENY"]="count"
            result=subprocess.run([runtime,*argv],cwd=project,env=env,capture_output=True,timeout=120)
            if result.returncode!=expected or not re.search(rb"peak [0-9]+ final 0",result.stderr) or b"ALARM" in result.stderr:
                raise RuntimeError((argv,result.returncode,result.stdout,result.stderr))
        for deny in [1,2,4,8,16,32,64,128]:
            env["MEO_DENY"]=str(deny)
            result=subprocess.run([runtime,"--compiler",str(compiler),"help"],cwd=project,env=env,capture_output=True,timeout=60)
            if not re.search(rb"peak [0-9]+ final 0",result.stderr):raise RuntimeError((deny,result.returncode,result.stdout,result.stderr))
        assert invoke([compiler,"run"],project).stdout.strip()==b"Hello, world!"
        print("PASS shared package runtime success/rejection and allocation denial, zero live bytes")
if __name__=="__main__":main()
