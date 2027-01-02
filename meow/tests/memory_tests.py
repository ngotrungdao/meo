"""Check actual Meow runtime cleanup plus native host-owner accounting."""
import argparse
import json
import os
import platform
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT))
from tests.support.compiler import toolchain
sys.path.insert(0,str(ROOT/"meow/scripts"))
from meow_pin import record


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--compiler',required=True,type=Path)
    a=p.parse_args()
    compiler=a.compiler.resolve(strict=True)
    cc=toolchain(compiler)
    parent=ROOT/'dist/meow-memory' if os.name=='nt' else Path(tempfile.gettempdir())/'meow-memory'
    parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=parent) as tmp:
        root=Path(tmp)
        def invoke(cmd,**kwargs):
            r=subprocess.run(list(map(str,cmd)),cwd=root,capture_output=True,timeout=180,**kwargs)
            if r.returncode:raise RuntimeError((cmd,r.returncode,r.stdout,r.stderr))
            return r
        suffix='.exe' if os.name=='nt' else ''
        probe=root/('host'+suffix)
        invoke([*cc,'-std=c99',ROOT/'meow/tests/host_probe.c','-o',probe])
        invoke([probe,root/'host.lock'])
        obj=root/'host.o'
        invoke([*cc,'-std=c99','-c',ROOT/'meow/tests/host_exports.c','-o',obj])
        shutil.copytree(ROOT/'meow/src',root/'src')
        shutil.copytree(ROOT/'meow/host/src/meowhost',root/'src/meowhost')
        sources=[root/'src/meow/main.meo']
        archive=root/'host.a'
        ar=compiler.parent/'llvm/bin/llvm-ar.exe' if os.name=='nt' else Path(shutil.which('llvm-ar') or '/usr/bin/ar')
        invoke([ar,'rcs',archive,obj])
        invoke([compiler,'--emit-c','--c-header',ROOT/'meow/tests/host_api.h','--native-lib',archive,*sources,root/'program.c'])
        runtime=root/('runtime'+suffix)
        # Keep sanitizer instrumentation usable for the full compiler/stdlib copy.
        # All runtime validation and allocation accounting remain enabled.
        invoke([*cc,'-O1','-std=c99','-DMEO_RUNTIME_VALIDATE','-DMEO_AUTHOR_MATRIX','-DMEO_TRACK_REALLOC','-DMEO_COUNT_ATTEMPTS','-DMEO_REPORT_LIVE_BYTES','-DMEO_AUTHOR_PROBE','-DPROCESS_ARGUMENT_PROBE','-I',root,ROOT/'tests/memory/allocations/providers/allocation_probe.c',obj,'-lm','-o',runtime])
        home=root/'home';(home/'bootstrap').mkdir(parents=True)
        shutil.copytree(ROOT/'meow/catalogue',home/'catalogue')
        host='windows-x64' if os.name=='nt' else 'macos-arm64' if platform.system()=='Darwin' else 'linux-x64'
        pin=record(compiler.parent,host)
        (home/'bootstrap/compiler-pin.json').write_text(json.dumps({'schema':1,'hosts':{host:pin}}),encoding='utf-8')
        env=os.environ.copy();env['MEOW_HOME']=str(home);env['MEOW_CACHE']=str(root/'cache')
        env['MEOW_PIN']=str(home/'bootstrap/compiler-pin.json')
        env['MEO_TOOLCHAIN_ROOT']=str(compiler.parent)
        env['MEO_CLANG']=os.environ.get('MEO_CLANG') or shutil.which('clang') or '/usr/bin/clang'
        sdk=Path(sys.executable).resolve();adapter=root/'sdk.toml'
        def step(arguments):
            return '{argv='+json.dumps(arguments)+'}'
        adapter.write_text('schema=1\nhost='+json.dumps(host)+'\n[[tools]]\nname="python"\npath='+json.dumps(sdk.name)+'\n[operations.devices]\nargv='+json.dumps(['{tool:python}','-c','print(42)'])+'\n'
            '[operations.deploy]\nsteps=['+step(['{tool:python}','-c','print(42)'])+','+step(['{tool:python}','-c','print(43)'])+']\n'
            '[operations.start]\nsteps=['+step(['{tool:python}','-c','import sys;sys.exit(7)'])+','+step(['{tool:python}','-c','from pathlib import Path;Path("must-not-run").touch()'])+']\n'
            '[operations.install]\nsteps=['+step(['{tool:python}','-c','from pathlib import Path;Path("must-not-run").touch()'])+','+step(['{tool:missing}'])+']\n',encoding='utf-8')
        cases=[(['--help'],0),(['commands','--json'],0),(['doctor'],1),(['bootstrap','install',str(compiler.parent)],0),(['doctor'],0),
               (['sdk','register','fixture',str(sdk.parent),str(adapter)],0),
               (['devices','--provider','fixture','--json'],0),
               (['app','deploy','--provider','fixture','--json'],0),
               (['app','start','--provider','fixture'],7),
               (['app','install','--provider','fixture'],1),
               (['sdk','remove','fixture'],0)]
        for argv,expected in cases:
            env['MEO_DENY']='count'
            r=subprocess.run([runtime,*argv],cwd=root,env=env,capture_output=True,timeout=120)
            if r.returncode != expected or not re.search(rb'peak [0-9]+ final 0',r.stderr):
                raise RuntimeError(('Meow runtime ledger',argv,r.returncode,r.stdout,r.stderr))
            assert not (root/'must-not-run').exists(), 'workflow rejection executed a later or unvalidated step'
        for deny in [1,2,4,8,16,32,64]:
            env['MEO_DENY']=str(deny)
            r=subprocess.run([runtime,'--help'],cwd=root,env=env,capture_output=True,timeout=60)
            if not re.search(rb'peak [0-9]+ final 0',r.stderr):
                raise RuntimeError(('Meow allocation ledger',deny,r.returncode,r.stdout,r.stderr))
        print('PASS Meow managed runtime and host cleanup, zero live bytes and bounded allocation denial')


if __name__=='__main__':main()
