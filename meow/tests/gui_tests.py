"""Create/check/build/run a Nuklear Meow app from an existing offline GUI SDK."""
import argparse
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'meow/scripts'))
from meow_pin import record


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--compiler',required=True,type=Path)
    p.add_argument('--sdk',required=True,type=Path)
    a=p.parse_args();compiler=a.compiler.resolve(strict=True);sdk=a.sdk.resolve(strict=True)
    host='windows-x64' if os.name=='nt' else 'macos-arm64' if platform.system()=='Darwin' else 'linux-x64'
    meow=ROOT/'meow/build'/('meow.exe' if os.name=='nt' else 'meow')
    parent=ROOT/'dist/meow-gui' if os.name=='nt' else Path(tempfile.gettempdir())/'meow-gui'
    parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='GUI β-',dir=parent) as tmp:
        work=Path(tmp);env=os.environ.copy()
        env['MEO_TOOLCHAIN_ROOT']=str(compiler.parent)
        env['MEO_CLANG']=env.get('MEO_CLANG') or shutil.which('clang') or '/usr/bin/clang'
        home=work/'home';(home/'bootstrap').mkdir(parents=True)
        shutil.copytree(ROOT/'meow/catalogue',home/'catalogue');shutil.copytree(ROOT/'meow/templates',home/'templates')
        (home/'bootstrap/compiler-pin.json').write_text(json.dumps({'schema':1,'hosts':{host:record(compiler.parent,host)}}),encoding='utf-8')
        env['MEOW_HOME']=str(home);env['MEOW_CACHE']=str(work/'cache')
        def run(exe,args,cwd=work,ok=True):
            r=subprocess.run([str(exe),*map(str,args)],cwd=cwd,env=env,capture_output=True,timeout=240)
            if (r.returncode==0)!=ok or b'ALARM' in r.stderr:raise RuntimeError((args,r.returncode,r.stdout,r.stderr))
            return r
        run(compiler,['build'],ROOT/'meow')
        run(compiler,['create','cli','control']);assert b'Hello, world!' in run(compiler,['run'],work/'control').stdout
        run(meow,['bootstrap','install',compiler.parent])
        prepared=work/'gui-sdk';prepared.mkdir()
        shutil.copytree(sdk/'vendor',prepared/'vendor');shutil.copy2(sdk/'LICENSE',prepared/'LICENSE')
        run(sys.executable,[ROOT/'meow/scripts/meow_gui_sdk.py','--root',prepared,'--host',host])
        run(meow,['sdk','register','gui',prepared,prepared/'meow-gui-sdk.toml'])
        run(meow,['create','app','counter'])
        project=work/'counter'
        assert (project/'meow.toml').is_file() and (project/'meow.lock').is_file() and not (project/'meo.toml').exists()
        with (project/'meow.toml').open('a',encoding='utf-8') as out:out.write('SDL_VIDEODRIVER = "dummy"\n')
        run(meow,['check'],project)
        run(meow,['build'],project)
        assert b'counter ready' in run(meow,['run','--','--demo'],project).stdout
        # LSP and debug preparation must reject the same locked SDK edit.
        item=next((project/'vendor/nuklear_sdl/src').rglob('*.meo'));original=item.read_bytes();item.write_bytes(original+b'\n')
        assert b'vendored SDK input changed' in run(meow,['check'],project,ok=False).stderr
        assert b'vendored SDK input changed' in run(meow,['project','--json'],project,ok=False).stderr
        assert b'vendored SDK input changed' in run(meow,['debug','--adapter-path'],project,ok=False).stderr
        item.write_bytes(original)
        assert b'counter ready' in run(meow,['run','--','--demo'],project).stdout
        print('PASS Meow Nuklear app create/check/build/run, native runtime placement, content lock, debug/LSP rejection and repair')


if __name__=='__main__':main()
