"""Project C artifacts retain shared locking, diagnostics and debug maps."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',type=Path,required=True)
    parser.add_argument('--cc',type=Path,required=True)
    parser.add_argument('--parent',type=Path,help='Explicit filesystem for publication qualification')
    parser.add_argument('--expect-publication-rejection',action='store_true')
    args=parser.parse_args()
    compiler=args.compiler.resolve(strict=True); cc=args.cc.resolve(strict=True)
    env=os.environ.copy()
    with tempfile.TemporaryDirectory(prefix='meow-source-artifact-',dir=args.parent) as temporary:
        root=Path(temporary)
        def run(command,cwd=root,ok=True):
            result=subprocess.run(list(map(str,command)),cwd=cwd,env=env,capture_output=True,timeout=120)
            if (result.returncode==0)!=ok or b'ALARM' in result.stderr:
                raise RuntimeError((command,result.returncode,result.stdout,result.stderr))
            return result
        run([compiler,'create','cli','calc'])
        project=root/'calc'
        assert b'Hello, world!' in run([compiler,'run'],project).stdout
        manifest=project/'meo.toml'
        manifest.write_text('[package]\nname="calc"\nkind="library"\nartifact="c-source"\n',encoding='utf8')
        source=project/'src/calc/main.meo'
        source.write_text('module calc;\nexport "C" int64 add(int64 leftValue,int64 rightValue){\n    int64 sumValue=leftValue+rightValue;\n    return sumValue;\n}\n',encoding='utf8')
        if args.expect_publication_rejection:
            for debug in (False,True):
                failed_publication=run([compiler,'build',*(['--debug'] if debug else [])],project,False)
                assert b'cannot publish library bundle' in failed_publication.stderr,failed_publication.stderr
                assert not list(project.rglob('.meo-library-*'))
                assert not list(project.rglob('.meodbg-*'))
            print('PASS unsupported atomic publication rejects source artifacts and removes staged C/maps')
            return
        for debug in (False,True):
            output=run([compiler,'build',*(['--debug'] if debug else [])],project)
            bundle=Path(output.stdout.decode().strip())
            assert bundle.suffix=='.meoc',bundle
            units=list(bundle.glob('*.c'))
            assert len(units)==1 and (bundle/'calc.h').is_file(),list(bundle.iterdir())
            assert not any(bundle.glob('*.dll')) and not any(bundle.glob('*.so')) and not any(bundle.glob('*.dylib'))
            if debug:
                mapping=json.loads((bundle/'source.meodbg.json').read_text())
                paths = [Path(item["path"]) for item in mapping["sources"]]
                assert any(path.is_file() and path.samefile(source) for path in paths), paths
                generated=units[0].read_text(encoding='utf8')
                assert str(units[0]).replace('\\','/') in generated,'debug directives name a temporary generated file'
            consumer=root/'consumer.c'
            consumer.write_text('#include "calc.h"\nint main(void){meo_context *ctx=0;int64_t value=0;if(meo_p4_calc_context_create(&ctx)!=MEO_OK)return 1;int status=meo_p4_calc_add(ctx,19,23,&value);int drop=meo_p4_calc_context_destroy(ctx);return status||drop||value!=42;}\n',encoding='utf8')
            binary=root/('consumer.exe' if os.name=='nt' else 'consumer')
            flags=['-DMEO_LIBRARY_RUNTIME','-I',bundle,'-I',compiler.parent/'stdlib']
            if os.name=='nt':
                tools=Path(env.get('MEO_TOOLCHAIN_ROOT',compiler.parent))
                flags+=['--no-default-config','--target=x86_64-w64-windows-gnu','--sysroot='+str(tools/'mingw'),'-fuse-ld=lld']
            else: flags+=['-lm','-lpthread','-fsanitize=address,undefined','-fno-sanitize-recover=all']
            if os.name!='nt' and os.uname().sysname!='Darwin':flags+=['-ldl']
            run([cc,*flags,units[0],consumer,'-o',binary])
            run([binary])
            previous={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in bundle.iterdir()}
            before=source.read_text();source.write_text('module calc; export "C" int64 add(){return missing();}',encoding='utf8')
            failed=run([compiler,'build',*(['--debug'] if debug else [])],project,False)
            diagnostic_path, separator, detail = failed.stderr.partition(b':1:')
            assert (separator and b'missing' in detail and
                    os.path.samefile(Path(diagnostic_path.decode('utf-8')), source)), failed.stderr
            assert previous=={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in bundle.iterdir()}
            source.write_text(before,encoding='utf8')
        manifest.write_text('[package]\nname="calc"\nkind="application"\nartifact="c-source"\n',encoding='utf8')
        assert b'require a library package' in run([compiler,'build'],project,False).stderr
        manifest.write_text('[package]\nname="calc"\nkind="library"\nartifact="unknown"\n',encoding='utf8')
        rejected=run([compiler,'build'],project,False)
        assert b'package.artifact must be native or c-source' in rejected.stderr
        manifest.write_text('[package]\nname="calc"\nkind="library"\nartifact="native"\n',encoding='utf8')
        assert b'debug profile requires an application package' in run([compiler,'build','--debug'],project,False).stderr
        (project/'native').mkdir()
        (project/'native/bridge.h').write_text('#include <stdint.h>\nstatic int64_t native_add(int64_t value){return value;}\n',encoding='utf8')
        manifest.write_text('[package]\nname="calc"\nkind="library"\nartifact="c-source"\n[native]\nsource="native/bridge.h"\n',encoding='utf8')
        source.write_text('module calc; extern "C" int64 native_add(int64 xValue); export "C" int64 add(int64 leftValue,int64 rightValue){unsafe{return native_add(leftValue+rightValue);}}',encoding='utf8')
        assert b'native provider export is unavailable' in run([compiler,'build'],project,False).stderr
        assert not list(project.rglob('.meo-library-*')),'failed build leaked a stage'
        print('PASS real CLI project, shared C artifact publication, C consumer, debug map and rejection preservation')


if __name__=='__main__':main()
