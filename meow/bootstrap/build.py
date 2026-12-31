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
    a=parser.parse_args()
    compiler=a.compiler.resolve(strict=True)
    pin=json.loads((ROOT/'meow/bootstrap/compiler-pin.json').read_text(encoding='utf-8'),object_pairs_hook=unique)
    host='windows-x64' if os.name=='nt' else 'macos-arm64' if platform.system()=='Darwin' and platform.machine()=='arm64' else 'linux-x64'
    if pin.get('schema')!=1 or host not in pin.get('hosts',{}):raise ValueError('no qualified seed for this host')
    spec=pin['hosts'][host]
    if spec.get('compiler_inputs')!=compiler_inputs():
        raise ValueError('Meo inputs changed: qualify and refresh the Meow compiler pin before bootstrapping')
    if compiler.name!=spec['executable']:raise ValueError('selected compiler name differs from pin')
    base=compiler.parent
    identity=spec['executable']+'\n'
    seen=set()
    for item in spec['files']:
        name=item['path'];part=Path(name)
        if part.is_absolute() or '..' in part.parts or name in seen:raise ValueError('invalid seed file path')
        seen.add(name)
        file=base/part
        if file.is_symlink() or not file.resolve(strict=True).is_relative_to(base):raise ValueError('seed path escape')
        digest=file_digest(file)
        if digest!=item['sha256']:raise ValueError('seed mismatch: '+name)
        identity+=name+'\t'+digest+'\n'
    if hashlib.sha256(identity.encode()).hexdigest()!=spec['id']:raise ValueError('seed identity mismatch')
    env=os.environ.copy()
    if spec['toolchain_env']=='MEO_TOOLCHAIN_ROOT':
        env['MEO_TOOLCHAIN_ROOT']=str((a.toolchain_root or Path(env.get('MEO_TOOLCHAIN_ROOT',base))).resolve(strict=True))
    else:
        env['MEO_CLANG']=str((a.clang or Path(env.get('MEO_CLANG') or shutil.which('clang') or '/usr/bin/clang')).resolve(strict=True))
    if a.cache:env['MEOW_CACHE']=str(a.cache.resolve())
    env['MEOW_HOME']=str(ROOT/'meow')
    for item in spec['toolchain_files']:
        path=Path(env[spec['toolchain_env']])
        if item['path']:path=path/item['path']
        digest=file_digest(path)
        if digest!=item['sha256']:raise ValueError('toolchain mismatch: '+str(path))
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
