"""Real-project interactive I/O, SDK adapters, original-source LSP and DAP."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import queue
import shutil
import subprocess
import sys
import tempfile
import threading
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT/'meow/scripts'))
from meow_pin import record
from tests.tooling.lsp.lsp_client import LspClient
from tests.tooling.debugger.debug_engine_probe import Dap
from tests.support.compiler import toolchain


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler',type=Path,required=True)
    parser.add_argument('--installed-editor',action='store_true')
    parser.add_argument('--code',type=Path,help='Explicit native VS Code CLI for the installed-editor lane')
    parser.add_argument('--skip-editor',action='store_true',help='Omit editor acceptance for this run; still test transport/LSP/DAP')
    a=parser.parse_args(); compiler=a.compiler.resolve(strict=True)
    host='windows-x64' if os.name=='nt' else 'macos-arm64' if platform.system()=='Darwin' else 'linux-x64'
    meow=ROOT/'meow/build'/('meow.exe' if os.name=='nt' else 'meow')
    parent=ROOT/'dist/meow-sessions' if os.name=='nt' else Path(tempfile.gettempdir())/'meow-sessions'
    parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='Session β-',dir=parent) as temporary:
        work=Path(temporary);env=os.environ.copy()
        env['MEO_TOOLCHAIN_ROOT']=str(compiler.parent)
        env['MEO_CLANG']=env.get('MEO_CLANG') or shutil.which('clang') or '/usr/bin/clang'
        home=work/'home';(home/'bootstrap').mkdir(parents=True)
        shutil.copytree(ROOT/'meow/catalogue',home/'catalogue')
        shutil.copytree(ROOT/'meow/templates',home/'templates')
        (home/'bootstrap/compiler-pin.json').write_text(json.dumps({'schema':1,'hosts':{host:record(compiler.parent,host)}}),encoding='utf-8')
        env['MEOW_HOME']=str(home);env['MEOW_CACHE']=str(work/'cache')
        env['MEOW_PIN']=str(home/'bootstrap/compiler-pin.json')
        def run(exe,args,cwd=work,ok=True,input=None):
            options={}
            if os.name!='nt' and list(args[:2])==['bootstrap','install']:
                import resource
                def descriptor_limit():
                    soft,hard=resource.getrlimit(resource.RLIMIT_NOFILE)
                    resource.setrlimit(resource.RLIMIT_NOFILE,(min(128,soft),hard))
                options['preexec_fn']=descriptor_limit
            r=subprocess.run([str(exe),*map(str,args)],cwd=cwd,env=env,input=input,capture_output=True,timeout=180,**options)
            if (r.returncode==0)!=ok or b'ALARM' in r.stderr:raise RuntimeError((args,r.returncode,r.stdout,r.stderr))
            return r
        run(compiler,['build'],ROOT/'meow')
        run(meow,['bootstrap','install',compiler.parent])
        run(compiler,['create','cli','legacy'])
        assert b'Hello, world!' in run(meow,['run'],work/'legacy').stdout
        run(meow,['create','cli','owned'])
        project=work/'owned';source=project/'src/owned/main.meo'
        source.write_text('module owned; import std.console; void main() { console.writeExact("ready>"); console.LineResult input = console.readLine(); if (input.available) { console.writeExact(input.value); } console.writeError("stderr"); }',encoding='utf-8')
        run(meow,['build'],project)
        child=subprocess.Popen([meow,'run'],cwd=project,env=env,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
        ready=queue.Queue()
        threading.Thread(target=lambda:ready.put(child.stdout.read(6)),daemon=True).start()
        try:
            assert ready.get(timeout=30)==b'ready>', 'stdout was buffered until EOF'
            out,err=child.communicate(b'input\x00\xce\xb2\n',timeout=30)
            assert child.returncode==0 and out==b'input\x00\xce\xb2' and err==b'stderr',(child.returncode,out,err)
        finally:
            if child.poll() is None:child.kill();child.wait(timeout=10)
        print('PASS interactive prompt before stdin, NUL/Unicode and separate stderr',flush=True)
        if os.name!='nt':
            import pty,select,time,signal
            pid,terminal=pty.fork()
            if pid==0:
                os.chdir(project);os.execve(str(meow),[str(meow),'run'],env)
            tty_output=b''
            try:
                deadline=time.monotonic()+30
                while b'ready>' not in tty_output and time.monotonic()<deadline:
                    if select.select([terminal],[],[],1)[0]:tty_output+=os.read(terminal,4096)
                assert b'ready>' in tty_output,tty_output
                os.write(terminal,b'tty-input\n')
                status=None
                while time.monotonic()<deadline:
                    waited,code=os.waitpid(pid,os.WNOHANG)
                    if waited:status=code;break
                    if select.select([terminal],[],[],0.1)[0]:
                        try:tty_output+=os.read(terminal,4096)
                        except OSError:pass
                assert status is not None and os.waitstatus_to_exitcode(status)==0,(status,tty_output)
                pid=0
                assert b'tty-input' in tty_output,tty_output
            finally:
                os.close(terminal)
                if pid:
                    os.kill(pid,signal.SIGKILL);os.waitpid(pid,0)
            print('PASS POSIX foreground terminal handoff and restoration',flush=True)


        (project/'native').mkdir()
        (project/'native/answer.h').write_text('#include <stdint.h>\nstatic int64_t answer(void){return 42;}\n',encoding='utf-8')
        config=project/'meow.toml';base_config=config.read_text()
        config.write_text(base_config+'\n[native]\nsource="native/answer.h"\n',encoding='utf-8')
        source.write_text('module owned; import std.console; extern "C" atomic_safe int64 answer(); void main(){ unsafe { console.print(answer()); } }',encoding='utf-8')
        native_output=run(meow,['run'],project).stdout
        assert native_output.replace(b'\r\n',b'\n')==b'42\n',native_output
        binary=project/'.meow/backend/build'/('owned.exe' if os.name=='nt' else 'owned')
        previous_binary=binary.read_bytes()
        (work/'outside.h').write_text('static int64_t answer(void){return 99;}',encoding='utf-8')
        config.write_text(base_config+'\n[native]\nsource="../outside.h"\n',encoding='utf-8')
        run(meow,['run'],project,ok=False)
        assert binary.read_bytes()==previous_binary
        config.write_text(base_config+'\n[native]\nsource="native/answer.h"\n',encoding='utf-8')
        config.write_text(base_config+'\n[environment]\nmeo_toolchain_root="untrusted"\n',encoding='utf-8')
        assert b'cannot override Meo tool selection' in run(meow,['debug','--adapter-path'],project,ok=False).stderr
        config.write_text(base_config+'\n[native]\nsource="native/answer.h"\n',encoding='utf-8')
        print('PASS original native inputs, confinement rejection and prior-executable preservation',flush=True)

        # Explicitly registered fixture SDK exercises the real adapter interpreter.
        python=Path(sys.executable).resolve();adapter=work/'adapter.toml'
        def steps(items):
            return '['+','.join('{'+','.join(json.dumps(key)+'='+json.dumps(value) for key,value in item.items())+'}' for item in items)+']'
        packager='import os,sys,pathlib,time\nassert os.environ["MEOW_FIXTURE"]=="child-only-β"\ngate=os.environ.get("MEOW_PACKAGE_GATE")\nif gate:\n    pathlib.Path(gate+".ready").write_text("ready")\n    while not pathlib.Path(gate).exists():time.sleep(0.01)\npathlib.Path(sys.argv[2]).write_bytes(pathlib.Path(sys.argv[1]).read_bytes())\nif os.environ.get("MEOW_PACKAGE_FAIL"):sys.exit(7)\nprint("packaged")\n'
        adapter.write_text('schema=1\nhost='+json.dumps(host)+'\n[[tools]]\nname="python"\npath='+json.dumps(python.name)+'\n'
            '[operations.devices]\nargv='+json.dumps(["{tool:python}","-c","print(42)"])+ '\n'
            '[operations.logs]\nstream=true\nargv='+json.dumps(["{tool:python}","-c",'import os,sys;assert os.environ["MEOW_FIXTURE"]=="child-only-β";sys.stdout.buffer.write(bytes(range(256))*8192);sys.stderr.write("sdk-error")'])+'\n'
            '[environment]\nMEOW_FIXTURE="child-only-β"\n'
            '[operations.stop]\nstream=true\nargv='+json.dumps(["{tool:python}","-c",'import os,time;print(os.getpid(),flush=True);time.sleep(60)'])+'\n'
            '[operations.package]\nargv='+json.dumps(["{tool:python}","-c",packager,"{artifact}","{output}"])+ '\n'
            '[operations.deploy]\nsteps='+steps([
                {'argv':['{tool:python}','-c','from pathlib import Path;Path("workflow-marker").write_text("installed");print("installed")']},
                {'argv':['{tool:python}','-c','from pathlib import Path;assert Path("workflow-marker").read_text()=="installed";print("launched")']}])+'\n'
            '[operations.start]\nsteps='+steps([
                {'argv':['{tool:python}','-c','import sys;print("first failure");sys.exit(17)']},
                {'argv':['{tool:python}','-c','from pathlib import Path;Path("must-not-run").touch()']}])+'\n'
            '[operations.install]\nsteps='+steps([
                {'argv':['{tool:python}','-c','from pathlib import Path;Path("must-not-run").touch()']},
                {'argv':['{tool:missing}']}])+'\n'
            '[operations.capture]\nsteps='+steps([
                {'argv':['{tool:python}','-c','print("captured preflight output")']},
                {'argv':['{tool:python}','-c','import sys;sys.stdout.buffer.write(bytes(range(256)))'],'stream':True}])+'\n',encoding='utf-8')
        run(meow,['sdk','register','fixture',python.parent,adapter],project)
        assert run(meow,['sdk','verify','fixture'],project).returncode==0
        data=json.loads(run(meow,['devices','--provider','fixture','--json'],project).stdout)
        assert data['schema']==1 and data['status']==0 and data['output'].strip()=='42'
        deployed=json.loads(run(meow,['app','deploy','--provider','fixture','--json'],project).stdout)
        assert deployed['completedSteps']==2 and deployed['output'].splitlines()==['installed','launched'],deployed
        failed_workflow=json.loads(run(meow,['app','start','--provider','fixture'],project,ok=False).stdout)
        assert failed_workflow['status']==17 and failed_workflow['completedSteps']==0,failed_workflow
        assert not (project/'must-not-run').exists()
        run(meow,['app','install','--provider','fixture'],project,ok=False)
        assert not (project/'must-not-run').exists(),'invalid later step executed the earlier action'
        assert run(meow,['app','capture','--provider','fixture'],project).stdout==bytes(range(256))
        print('PASS ordered SDK workflows, first failure, complete preflight and final binary stream',flush=True)
        # Exercise the shipped Android descriptor with a test-owned argv probe.
        # This qualifies descriptor interpretation, not an Android application.
        sdk_root=work/'android-sdk';(sdk_root/'platform-tools').mkdir(parents=True)
        adb_source=work/'adb_probe.c'
        adb_source.write_text('#include <stdio.h>\n#include <stdlib.h>\n#include <string.h>\n'
            'int main(int argc,char **argv){'
            'if(argc==6 && !strcmp(argv[3],"install") && !strcmp(argv[4],"-r")) {'
            'puts("install");if(getenv("MEOW_FAKE_INSTALL_FAIL"))return 23;'
            'FILE *f=fopen("deploy-installed","wb");if(!f)return 40;return fclose(f)!=0;}'
            'if(argc==8 && !strcmp(argv[3],"shell") && !strcmp(argv[4],"am") && !strcmp(argv[5],"start") && !strcmp(argv[6],"-n") && !strcmp(argv[7],"fixture/.Activity")) {'
            'FILE *f=fopen("deploy-installed","rb");if(!f)return 41;if(fclose(f))return 42;puts("launch");return 0;}return 43;}\n',encoding='utf-8')
        fake_adb=sdk_root/'platform-tools'/('adb.exe' if os.name=='nt' else 'adb')
        compiled_adb=subprocess.run([*map(str,toolchain(compiler)),str(adb_source),'-o',str(fake_adb)],cwd=work,env=env,capture_output=True,timeout=90)
        if compiled_adb.returncode:raise RuntimeError((compiled_adb.stdout,compiled_adb.stderr))
        if os.name=='nt':
            for library_name in ['AdbWinApi.dll','AdbWinUsbApi.dll']:(sdk_root/'platform-tools'/library_name).write_bytes(b'test-owned descriptor input')
        run(meow,['sdk','register','androidfixture',sdk_root,ROOT/'meow/adapters/android.toml'],project)
        apk=project/'probe.apk';apk.write_bytes(b'test-owned argv fixture')
        deploy_args=['app','deploy','--provider','androidfixture','--device','fixture','--app','fixture/.Activity','--artifact',str(apk),'--json']
        android_deploy=json.loads(run(meow,deploy_args,project).stdout)
        assert android_deploy['completedSteps']==2 and android_deploy['output'].splitlines()==['install','launch'],android_deploy
        (project/'deploy-installed').unlink()
        env['MEOW_FAKE_INSTALL_FAIL']='1'
        try:
            android_failure=json.loads(run(meow,deploy_args,project,ok=False).stdout)
            assert android_failure['status']==23 and android_failure['completedSteps']==0 and android_failure['output'].splitlines()==['install'],android_failure
            assert not (project/'deploy-installed').exists()
        finally:env.pop('MEOW_FAKE_INSTALL_FAIL')
        run(meow,['sdk','remove','androidfixture'],project)
        print('PASS shipped Android deploy metadata: reinstall argv, ordered launch and failed-install stop (fixture only)',flush=True)
        raw=run(meow,['app','logs','--provider','fixture'],project)
        assert raw.stdout==bytes(range(256))*8192 and raw.stderr==b'sdk-error'
        assert b'--json is unavailable' in run(meow,['app','logs','--provider','fixture','--json'],project,ok=False).stderr
        if os.name!='nt':
            import signal,select
            cancelled=subprocess.Popen([meow,'app','stop','--provider','fixture'],cwd=project,env=env,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
            try:
                assert select.select([cancelled.stdout],[],[],30)[0],'SDK child did not start'
                sdk_pid=int(cancelled.stdout.readline())
                cancelled.send_signal(signal.SIGTERM)
                out,err=cancelled.communicate(timeout=15)
                assert cancelled.returncode==143,(cancelled.returncode,out,err)
                try:os.kill(sdk_pid,0)
                except ProcessLookupError:pass
                else:raise AssertionError('SDK child survived cancellation')
            finally:
                if cancelled.poll() is None:cancelled.kill();cancelled.wait(timeout=10)
            print('PASS SDK stream cancellation reaps child and releases leases',flush=True)
        else:
            import ctypes
            from ctypes import wintypes
            kernel=ctypes.WinDLL('kernel32',use_last_error=True)
            kernel.OpenProcess.argtypes=[wintypes.DWORD,wintypes.BOOL,wintypes.DWORD];kernel.OpenProcess.restype=wintypes.HANDLE
            kernel.WaitForSingleObject.argtypes=[wintypes.HANDLE,wintypes.DWORD];kernel.WaitForSingleObject.restype=wintypes.DWORD
            kernel.CloseHandle.argtypes=[wintypes.HANDLE]
            cancelled=subprocess.Popen([meow,'app','stop','--provider','fixture'],cwd=project,env=env,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
            started=queue.Queue()
            threading.Thread(target=lambda:started.put(cancelled.stdout.readline()),daemon=True).start()
            handle=None
            try:
                sdk_pid=int(started.get(timeout=30))
                handle=kernel.OpenProcess(0x00100000,False,sdk_pid)
                assert handle,'cannot observe SDK child lifetime'
                cancelled.kill();cancelled.communicate(timeout=15)
                assert kernel.WaitForSingleObject(handle,5000)==0,'SDK child survived Meow termination'
            finally:
                if handle:kernel.CloseHandle(handle)
                if cancelled.poll() is None:cancelled.kill();cancelled.wait(timeout=10)
            print('PASS Windows job closes SDK child on Meow termination',flush=True)

        run(meow,['app','install','--provider','fixture'],project,ok=False)
        run(meow,['sdk','register','fixture',python.parent,adapter],project,ok=False)
        inventory=project/'.meow/providers/fixture.json'
        original=inventory.read_text(); damaged=json.loads(original);damaged['tools'][0]['sha256']='0'*64
        inventory.write_text(json.dumps(damaged),encoding='utf-8')
        run(meow,['devices','--provider','fixture'],project,ok=False)
        inventory.write_text(original,encoding='utf-8')
        print('PASS SDK registration, readiness, exact binary stream beyond 1 MiB and unsupported operation',flush=True)

        bundled=json.loads(run(meow,['bundle','--provider','fixture'],project).stdout)
        published=Path(bundled['artifact']); assert published.is_file()
        # Packaging retains the Meow project lease after Meo releases its build lock.
        import time
        gate=work/'package-gate';gate_env=env.copy();gate_env['MEOW_PACKAGE_GATE']=str(gate)
        packaging=subprocess.Popen([meow,'bundle','--provider','fixture'],cwd=project,env=gate_env,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
        try:
            deadline=time.monotonic()+30
            while not Path(str(gate)+'.ready').exists() and packaging.poll() is None and time.monotonic()<deadline:time.sleep(0.01)
            assert Path(str(gate)+'.ready').exists(),'SDK packager did not reach its gate'
            run(meow,['build'],project,ok=False)
            run(meow,['devices','--provider','fixture','--json'],project)
            run(meow,['sdk','remove','fixture'],project,ok=False)
            gate.touch();out,err=packaging.communicate(timeout=120)
            assert packaging.returncode==0 and json.loads(out)['status']==0,(out,err)
        finally:
            gate.touch()
            if packaging.poll() is None:packaging.kill();packaging.wait(timeout=10)
        print('PASS bundle project lease prevents replacement while SDK readers remain concurrent',flush=True)

        state=project/'.meow/artifacts/fixture/current.json'; previous=state.read_bytes()
        before=source.read_text();source.write_text('module owned; void main(){ missing(); }',encoding='utf-8')
        run(meow,['bundle','--provider','fixture'],project,ok=False)
        assert state.read_bytes()==previous and published.is_file()
        source.write_text(before,encoding='utf-8')
        env['MEOW_PACKAGE_FAIL']='1'
        try:
            failed=json.loads(run(meow,['bundle','--provider','fixture'],project,ok=False).stdout)
            assert failed['status']==7 and 'artifact' not in failed,failed
            assert state.read_bytes()==previous and published.is_file()
        finally:env.pop('MEOW_PACKAGE_FAIL')
        for generation in range(2):
            source.write_text('module owned; import std.console; void main(){console.print('+str(10+generation)+');}',encoding='utf-8')
            current=json.loads(run(meow,['bundle','--provider','fixture'],project).stdout)
            assert Path(current['artifact']).is_file()
            assert len(list(state.parent.glob('*.bin')))<=2
            assert not list(state.parent.glob('.stage-*'))
        source.write_text(before,encoding='utf-8')
        assert 'MEOW_FIXTURE' not in os.environ
        print('PASS SDK bundle uses Meo build, isolated child environment, atomic publication and failed-build preservation',flush=True)

        source.write_text('module owned;\nimport std.console;\nimport std.filesystem;\nvoid main() {\n    int64 answer = 42;\n    console.print(answer);\n    console.print(filesystem.readText("marker.txt"));\n}\n',encoding='utf-8')
        (project/'marker.txt').write_text('debug cwd',encoding='utf-8')
        info=json.loads(run(meow,['project','--json'],project).stdout)
        assert not (project/'meo.toml').exists()
        protected=project/'sdk.dat'
        protected_bytes=b'\x00locked-sdk-input'
        protected.write_bytes(protected_bytes)
        (project/'meow.lock').write_text(json.dumps({'schema':1,'host':host,'files':{'sdk.dat':hashlib.sha256(protected_bytes).hexdigest(),'src/owned/main.meo':hashlib.sha256(source.read_bytes()).hexdigest()}}),encoding='utf-8')
        info=json.loads(run(meow,['project','--json'],project).stdout)
        lsp=LspClient([str(meow),'lsp','--stdio'],cwd=project,env=env)
        try:
            request=lsp.send_request('initialize',{'rootUri':Path(info['backendRoot']).as_uri(),'capabilities':{}})
            assert 'result' in lsp.response(request,timeout=30)
            lsp.send_notification('initialized',{})
            lsp.send_notification('textDocument/didOpen',{'textDocument':{'uri':source.as_uri(),'languageId':'meo','version':1,'text':source.read_bytes().decode('utf8')}})
            request=lsp.send_request('textDocument/documentSymbol',{'textDocument':{'uri':source.as_uri()}})
            assert 'error' not in lsp.response(request,timeout=30)
            lsp.send_notification('textDocument/didChange',{'textDocument':{'uri':source.as_uri(),'version':2},'contentChanges':[{'text':source.read_bytes().decode('utf8')+'\n'}]})
            request=lsp.send_request('textDocument/documentSymbol',{'textDocument':{'uri':source.as_uri()}})
            denied=lsp.response(request,timeout=30)
            assert 'error' in denied or not denied.get('result'),denied
            lsp.send_notification('textDocument/didChange',{'textDocument':{'uri':source.as_uri(),'version':3},'contentChanges':[{'text':source.read_bytes().decode('utf8')}]})
            protected.write_bytes(protected_bytes+b'\n')
            request=lsp.send_request('textDocument/documentSymbol',{'textDocument':{'uri':source.as_uri()}})
            denied=lsp.response(request,timeout=30)
            assert 'error' in denied or not denied.get('result'),denied
            rejected=run(compiler,['check'],Path(info['backendRoot']),ok=False)
            assert b'verified input' in rejected.stderr and b'sdk.dat' in rejected.stderr,rejected.stderr
            protected.write_bytes(protected_bytes)
            request=lsp.send_request('textDocument/documentSymbol',{'textDocument':{'uri':source.as_uri()}})
            restored=lsp.response(request,timeout=30)
            assert restored.get('result'),restored
            metadata=project/'meow.toml';metadata_bytes=metadata.read_bytes()
            metadata.write_bytes(metadata_bytes+b'\n')
            request=lsp.send_request('textDocument/documentSymbol',{'textDocument':{'uri':source.as_uri()}})
            denied=lsp.response(request,timeout=30)
            assert 'error' in denied or not denied.get('result'),denied
            metadata.write_bytes(metadata_bytes)
            # Shared compiler lease permits a build; an update stays exclusive.
            run(meow,['build'],project)
            run(meow,['bootstrap','install',compiler.parent],project,ok=False)
            request=lsp.send_request('shutdown');lsp.response(request,timeout=15)
            lsp.send_notification('exit');lsp.process.wait(timeout=15)
        finally:lsp.close()
        print('PASS original-source LSP, concurrent build and in-use seed protection',flush=True)

        adapter_path=run(compiler,['debug','--adapter-path'],project).stdout.decode().strip()
        env['MEO_LLDB_DAP']=adapter_path
        with patch.dict(os.environ,env):
            dap=Dap([str(meow),'debug','--dap'],project,work/'dap.log')
        def reply(seq):
            response=dap.response(seq,timeout=120)
            if not response.get('success'):raise RuntimeError(response)
            return response.get('body',{})
        try:
            reply(dap.send('initialize',{'adapterID':'lldb','linesStartAt1':True,'columnsStartAt1':True,'pathFormat':'path','supportsConfigurationDoneRequest':True}))
            launch=dap.send('launch',{});dap.event('initialized',timeout=120)
            points=reply(dap.send('setBreakpoints',{'source':{'path':str(source)},'breakpoints':[{'line':6}]}))
            assert points['breakpoints'][0]['verified'],points
            reply(dap.send('configurationDone'));reply(launch)
            stopped=dap.event('stopped',timeout=60);thread=stopped['body']['threadId']
            stack=reply(dap.send('stackTrace',{'threadId':thread}))['stackFrames']
            assert Path(stack[0]['source']['path']).resolve()==source.resolve(),stack
            value=reply(dap.send('evaluate',{'frameId':stack[0]['id'],'expression':'answer','context':'watch'}))
            assert '42' in value['result'],value
            reply(dap.send('continue',{'threadId':thread}));dap.event('terminated',timeout=60)
            reply(dap.send('disconnect',{'terminateDebuggee':True}))
            dap.process.wait(timeout=15)
            assert 'debug cwd' in json.dumps(dap.history), dap.history
        finally:dap.close()
        assert 'ALARM' not in (work/'dap.log').read_text(errors='replace')
        print('PASS Meow DAP original-source breakpoint, frame, watch, continue and teardown',flush=True)
        if a.skip_editor:
            print("SKIP Node/installed editor: explicitly omitted with --skip-editor",flush=True)
            return
        from tests.tooling.editor.check_meo_vscode_commands import node_command
        node,node_env=node_command()
        if not node:raise RuntimeError('VS Code integration requires Node or VS Code Electron')
        node_env.update(env)
        result=subprocess.run([*node,str(ROOT/'meow/tests/vscode/meow_test.js'),str(meow),str(project)],
                              env=node_env,cwd=ROOT,capture_output=True,timeout=120)
        if result.returncode:raise RuntimeError((result.stdout,result.stderr))
        print(result.stdout.decode(),end='',flush=True)
        if a.installed_editor:
            from tests.tooling.editor.vscode_host import default_code,install_profile,run_host,retain_report
            code=a.code.resolve(strict=True) if a.code else default_code()
            if not code:raise RuntimeError('installed VS Code unavailable')
            settings=project/'.vscode/settings.json';settings.parent.mkdir(exist_ok=True)
            settings.write_text(json.dumps({'meo.compilerPath':str(work/'wrong-meo'),'meow.executablePath':str(meow),'meo.lsp.enabled':True}),encoding='utf-8')
            profile=install_profile(code,work,None)
            report=work/'meow-editor-report.json'
            editor_env=env.copy();editor_env.update(MEOW_TEST_SOURCE=str(source),MEOW_TEST_PROJECT=str(project),MEOW_TEST_REPORT=str(report))
            run_host(code,[*profile,'--extensionTestsPath',str(ROOT/'meow/tests/vscode/meow_host_test.js'),'--disable-workspace-trust','--skip-welcome','--skip-release-notes','--disable-updates','--disable-gpu','--wait','--new-window',str(project)],editor_env,report,180)
            retain_report(code,compiler,work/'meo.vsix',report,ROOT/'dist/meow/installed-editor'/host)
            print('PASS installed VS Code Meow original-source LSP and DAP breakpoint/watch/termination',flush=True)



if __name__=='__main__':main()
