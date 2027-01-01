"""Build Meow using an explicitly selected, byte-verified pinned Meo seed.
Only coordinates the existing Meo project build; normal bootstrap policy is Meo code.
"""
import argparse
import hashlib
import json
import os
import platform
from pathlib import Path
import shutil
import subprocess
import sys

ROOT=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'meow/scripts'))
from meow_pin import compiler_inputs


def unique(pairs):
    result={}
    for key,value in pairs:
        if key in result:raise ValueError('duplicate pin key: '+key)
        result[key]=value
    return result


def file_digest(path):
    digest=hashlib.sha256()
    with path.open('rb') as source:
        for chunk in iter(lambda:source.read(1048576),b''):digest.update(chunk)
    return digest.hexdigest()


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',required=True,type=Path)
    parser.add_argument('--toolchain-root',type=Path)
    parser.add_argument('--clang',type=Path)
    parser.add_argument('--cache',type=Path)
    parser.add_argument('--pin',type=Path,
                        help='temporary host-qualified compiler pin generated for this candidate')
    a=parser.parse_args()
    compiler=a.compiler.resolve(strict=True)
    base=compiler.parent
    pin_path=a.pin.resolve(strict=True) if a.pin else ROOT/'meow/bootstrap/compiler-pin.json'
    pin=json.loads(pin_path.read_text(encoding='utf-8'),object_pairs_hook=unique)
    host='windows-x64' if os.name=='nt' else 'macos-arm64' if platform.system()=='Darwin' and platform.machine()=='arm64' else 'linux-x64'
    if pin.get('schema')!=1 or host not in pin.get('hosts',{}):raise ValueError('no qualified seed for this host')
    spec=pin['hosts'][host]
    if spec.get('compiler_inputs')!=compiler_inputs():
        raise ValueError('Meo inputs changed: qualify and refresh the Meow compiler pin before bootstrapping')
    sys.path.insert(0,str(ROOT/"scripts"))
    from bootstrap_seed import verify_seed
    env=verify_seed(compiler,spec,a.toolchain_root,a.clang)
    if a.cache:env["MEOW_CACHE"]=str(a.cache.resolve())
    env["MEOW_HOME"]=str(ROOT/"meow")
    env["MEOW_PIN"]=str(pin_path)
    subprocess.run([compiler,'build','--locked','--offline'],cwd=ROOT/'meow',env=env,check=True)
    meow=ROOT/'meow/build'/('meow.exe' if os.name=='nt' else 'meow')
    subprocess.run([meow,'bootstrap','install',base],cwd=ROOT/'meow',env=env,check=True)
    subprocess.run([meow,'doctor'],cwd=ROOT/'meow',env=env,check=True)
    # The second pass proves the cached pinned compiler can rebuild Meow itself.
    status=json.loads(subprocess.check_output([meow,'bootstrap','status'],env=env))
    cached=Path(status['cache'])/status['active']/spec['executable']
    subprocess.run([cached,'build','--locked','--offline'],cwd=ROOT/'meow',env=env,check=True)
    source_digest=hashlib.sha256()
    inputs=[ROOT/'meow/meo.toml',ROOT/'meow/meo.lock',*sorted((ROOT/'meow/src').rglob('*.meo')),*sorted((ROOT/'meow/host').rglob('*')),*sorted((ROOT/'meow/catalogue').rglob('*')),*sorted((ROOT/'meow/templates').rglob('*'))]
    for path in inputs:
        if path.is_file():source_digest.update(path.relative_to(ROOT).as_posix().encode()+b'\0'+bytes.fromhex(file_digest(path)))
    receipt={'schema':1,'compiler_pin':spec['id'],'meow_source_inputs':source_digest.hexdigest(),'meow_binary':file_digest(meow)}
    (ROOT/'meow/build/meow-receipt.json').write_text(json.dumps(receipt,indent=2)+'\n',encoding='utf-8')
    print('PASS Meow built from verified seed and rebuilt from its pinned cache')


if __name__=='__main__':main()
