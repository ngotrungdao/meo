"""Real CLI projects acquiring Git packages through both front ends."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import shlex
import signal
import subprocess
import sys
import tempfile
import time
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT))
from tests.tooling.lsp.lsp_client import LspClient
from tests.tooling.debugger.debug_engine_probe import Dap

URL = "https://packages.invalid/source-fixture"
SOURCE = "module helpers;\nimport shared { identity };\npublic int64 doubleValue(int64 valueData) {\n    return identity(valueData) * 2;\n}\n"
APP = "module app;\nimport helpers { doubleValue };\nimport std.console { print };\nvoid main() {\n    print(doubleValue(21));\n}\n"

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler",type=Path,required=True)
    parser.add_argument("--debug",action="store_true")
    parser.add_argument("--meow",action="store_true")
    parser.add_argument("--cancel",action="store_true")
    parser.add_argument("--tool",type=Path)
    args=parser.parse_args()
    compiler=args.compiler.resolve()
    tool=(args.tool or ROOT/"tools/packages/build"/("meopackage.exe" if os.name=="nt" else "meopackage")).resolve()
    env=os.environ.copy();env.pop("MEOW_HOME",None);env.pop("MEOW_CACHE",None)
    env["MEO_PACKAGE_TOOL"]=str(tool)
    parent=ROOT/"dist/shared-package-tests" if os.name=="nt" else Path(tempfile.gettempdir())/"shared-package-tests"
    parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="Git package space β-",dir=parent) as directory:
        work=Path(directory).resolve();env["MEO_PACKAGE_CACHE"]=str(work/"cache")
        def run(argv,cwd=work,ok=True):
            if str(argv[0]) == "git": argv=["git","-c","core.hooksPath=","-c","commit.gpgSign=false",*argv[1:]]
            result=subprocess.run(list(map(str,argv)),cwd=cwd,env=env,capture_output=True,timeout=180)
            if (result.returncode==0)!=ok or b"ALARM" in result.stderr or b"release failed" in result.stderr or b"cleanup failed" in result.stderr:
                raise RuntimeError((argv,result.returncode,result.stdout,result.stderr))
            return result
        if args.tool is None:
            run([compiler,"update"],ROOT/"tools/packages")
            run([compiler,"build","--locked","--offline"],ROOT/"tools/packages")
        repo=work/"repository";repo.mkdir()
        run(["git","init","--template="],repo)
        run(["git","config","core.autocrlf","false"],repo)
        run([compiler,"create","package","helpers"],repo)
        run([compiler,"create","package","shared"],repo)
        helper=repo/"helpers/src/helpers/main.meo";helper.write_text(SOURCE,encoding="utf8")
        (repo/"shared/src/shared/main.meo").write_text("module shared; public int64 identity(int64 valueData) { return valueData; }\n",encoding="utf8")
        with (repo/"helpers/meo.toml").open("a",encoding="utf8") as manifest:
            manifest.write('\n[dependencies]\nshared = { path = "../shared" }\n')
        def commit(message):
            run(["git","add","."],repo)
            run(["git","-c","user.name=Meo Fixture","-c","user.email=fixture@example.invalid","commit","-m",message],repo)
            return run(["git","rev-parse","HEAD"],repo).stdout.decode().strip()
        first=commit("initial sources");run(["git","tag","v1"],repo)
        config=work/"gitconfig"
        run(["git","config","--file",config,"url."+repo.as_uri()+".insteadOf",URL])
        env["GIT_CONFIG_GLOBAL"]=str(config)
        run([compiler,"create","cli","app"])
        app=work/"app";source=app/"src/app/main.meo";source.write_text(APP,encoding="utf8")
        before=(app/"meo.toml").read_bytes()
        add=[compiler,"package","add","helpers","--git",URL,"--tag","v1","--subdir","helpers"]
        run(add,app)
        lock=app/"meo.sources.lock"
        def selections(project): return json.loads(run([compiler,"package","verify","--json"],project).stdout)["sources"]
        selected=selections(app)[0]
        assert selected["commit"]==first
        snapshot=app/".meo/packages"/selected["snapshot"]
        assert (snapshot/"shared/meo.toml").is_file(),"sibling package closure was lost"
        assert run([compiler,"run"],app).stdout.strip()==b"42"
        run([compiler,"build","--locked","--offline"],app)
        saved_lock=lock.read_bytes();run([compiler,"package","get","--locked","--offline"],app)
        assert lock.read_bytes()==saved_lock
        run([compiler,"package","verify"],app)
        run([compiler,"package","vendor"],app)
        shutil.rmtree(snapshot)
        # Restore using vendored sources with a deliberately empty shared cache.
        old_cache=env["MEO_PACKAGE_CACHE"];env["MEO_PACKAGE_CACHE"]=str(work/"empty-cache")
        run([compiler,"package","get","--locked","--offline"],app)
        env["MEO_PACKAGE_CACHE"]=old_cache
        assert run([compiler,"run"],app).stdout.strip()==b"42"
        protected=snapshot/"helpers/src/helpers/main.meo";original=protected.read_bytes()
        client=LspClient([str(compiler),"lsp","--stdio"],cwd=app,env=env)
        uri=source.as_uri()
        try:
            reply=client.request("initialize",{"processId":None,"rootUri":app.as_uri(),"capabilities":{}})
            assert "result" in reply,reply
            client.send_notification("initialized",{})
            client.send_notification("textDocument/didOpen",{"textDocument":{"uri":uri,"languageId":"meo","version":1,"text":APP}})
            def diagnostics(version):
                return client.notification("textDocument/publishDiagnostics",lambda m:m.get("params",{}).get("uri")==uri and m["params"].get("version")==version)["params"]["diagnostics"]
            assert not diagnostics(1)
            reply=client.request("textDocument/definition",{"textDocument":{"uri":uri},"position":{"line":4,"character":14}})
            targets=reply.get("result");assert targets,reply
            location=targets[0] if isinstance(targets,list) else targets
            target=Path(unquote(location["uri"].split("file://",1)[1]).lstrip("/") if os.name=="nt" else unquote(location["uri"].split("file://",1)[1]))
            assert target.resolve()==protected.resolve(),reply
            protected.write_bytes(original+b"\n")
            client.send_notification("textDocument/didChange",{"textDocument":{"uri":uri,"version":2},"contentChanges":[{"text":APP+"\n"}]})
            assert any("changed" in d["message"] or "verified" in d["message"] for d in diagnostics(2))
            protected.write_bytes(original)
            client.send_notification("workspace/didChangeWatchedFiles",{"changes":[{"uri":protected.as_uri(),"type":2}]})
            assert not diagnostics(2)
            client.request("shutdown");client.send_notification("exit",None);assert client.wait_exit()==0
        finally:
            client.close()
        if args.debug:
            # Dap inherits this isolated test process's environment.
            old_env=os.environ.copy();os.environ.update(env)
            dap=Dap([str(compiler),"debug","--dap"],app,work/"dap.log")
            try:
                assert dap.response(dap.send("initialize",{"adapterID":"lldb","linesStartAt1":True,"columnsStartAt1":True,"pathFormat":"path","supportsConfigurationDoneRequest":True})).get("success")
                launch=dap.send("launch",{});dap.event("initialized",timeout=120)
                reply=dap.response(dap.send("setBreakpoints",{"source":{"path":str(protected.resolve())},"breakpoints":[{"line":4}]}))
                assert reply.get("body",{}).get("breakpoints",[{}])[0].get("verified"),reply
                assert dap.response(dap.send("configurationDone",{})).get("success")
                assert dap.response(launch,timeout=120).get("success")
                stopped=dap.event("stopped",timeout=120);thread=stopped["body"]["threadId"]
                frames=dap.response(dap.send("stackTrace",{"threadId":thread}))["body"]["stackFrames"]
                assert Path(frames[0]["source"]["path"]).resolve()==protected.resolve(),frames
                continued=dap.send("continue",{"threadId":thread})
                assert dap.event("exited",timeout=60)["body"]["exitCode"]==0
                assert dap.response(continued).get("success")
                dap.response(dap.send("disconnect",{}));assert dap.process.wait(timeout=30)==0
            finally:
                dap.close();os.environ.clear();os.environ.update(old_env)
            print("PASS acquired-package source breakpoint and source map")
        helper.write_text(SOURCE.replace("* 2","* 4"),encoding="utf8")
        second=commit("updated sources");run(["git","tag","-f","v1"],repo)
        run([compiler,"package","get","--locked","--offline"],app)
        assert lock.read_bytes()==saved_lock,"get followed a moved tag"
        run([compiler,"package","upgrade","helpers"],app)
        assert selections(app)[0]["commit"]==second
        assert run([compiler,"run"],app).stdout.strip()==b"84"
        run([compiler,"package","gc"],app)
        assert not (Path(old_cache)/selected["snapshot"]).exists(),"unreferenced shared cache entry was retained"
        # Unknown cache entries are preserved.
        unknown=Path(old_cache)/"user-notes";unknown.mkdir();(unknown/"keep").write_text("user data")
        run([compiler,"package","gc"],app);assert (unknown/"keep").read_text()=="user data"
        # Rejected requests preserve every project transaction and the prior executable.
        executable=app/"build"/("app.exe" if os.name=="nt" else "app")
        binary=hashlib.sha256(executable.read_bytes()).hexdigest()
        manifest=(app/"meo.toml").read_bytes();locked=lock.read_bytes();graph=(app/"meo.lock").read_bytes()
        for bad in [
            ["bad","--git","https://user:secret@example.invalid/repo","--tag","v1"],
            ["bad","--git",URL,"--tag","missing","--subdir","helpers"],
            ["bad","--git",URL,"--tag","v1","--subdir","../escape"],
            ["bad","--git",URL,"--tag","v1","--subdir","missing"],
        ]:
            failed=run([compiler,"package","add",*bad],app,False)
            assert b"secret" not in failed.stdout+failed.stderr
            assert (app/"meo.toml").read_bytes()==manifest and lock.read_bytes()==locked and (app/"meo.lock").read_bytes()==graph
            assert hashlib.sha256(executable.read_bytes()).hexdigest()==binary
            assert not (app/".meo/package-transaction.toml").exists()
        # Reject native recipes, special Git entries, pointer payloads and cycles.
        def rejected_tag(tag, expected):
            failed=run([compiler,"package","add","bad","--git",URL,"--tag",tag,"--subdir","helpers"],app,False)
            assert expected in failed.stderr,(tag,failed.stderr)
            assert (app/"meo.toml").read_bytes()==manifest and lock.read_bytes()==locked and (app/"meo.lock").read_bytes()==graph
            assert hashlib.sha256(executable.read_bytes()).hexdigest()==binary
            assert not (app/".meo/package-transaction.toml").exists()
        helper_manifest=repo/"helpers/meo.toml";helper_original=helper_manifest.read_bytes()
        helper_manifest.write_bytes(helper_original+b'\n[native]\nsource = "native.h"\n')
        (repo/"helpers/native.h").write_text("/* fixture only */\n")
        commit("unsupported native recipe");run(["git","tag","native"],repo)
        rejected_tag("native",b"native inputs")
        helper_manifest.write_bytes(helper_original);(repo/"helpers/native.h").unlink();commit("restore package")
        oid=run(["git","rev-parse","HEAD:helpers/README.md"],repo).stdout.decode().strip()
        run(["git","update-index","--add","--cacheinfo","120000,"+oid+",link"],repo)
        run(["git","-c","user.name=Meo Fixture","-c","user.email=fixture@example.invalid","commit","-m","symlink entry"],repo);run(["git","tag","symlink"],repo)
        rejected_tag("symlink",b"unsupported Git mode")
        run(["git","update-index","--force-remove","link"],repo)
        run(["git","update-index","--add","--cacheinfo","160000,"+second+",submodule"],repo)
        run(["git","-c","user.name=Meo Fixture","-c","user.email=fixture@example.invalid","commit","-m","gitlink entry"],repo);run(["git","tag","submodule"],repo)
        rejected_tag("submodule",b"unsupported Git mode")
        run(["git","update-index","--force-remove","submodule"],repo)
        (repo/"pointer.bin").write_text("version https://git-lfs.github.com/spec/v1\noid sha256:"+"0"*64+"\nsize 1\n")
        commit("LFS pointer");run(["git","tag","lfs"],repo)
        rejected_tag("lfs",b"Git LFS")
        (repo/"pointer.bin").unlink();commit("remove pointer")
        run(["git","update-index","--add","--cacheinfo","100644,"+oid+",HELPERS/new.txt"],repo)
        run(["git","-c","user.name=Meo Fixture","-c","user.email=fixture@example.invalid","commit","-m","case-colliding directories"],repo);run(["git","tag","case-collision"],repo)
        rejected_tag("case-collision",b"collision")
        run(["git","update-index","--force-remove","HELPERS/new.txt"],repo)
        shared_manifest=repo/"shared/meo.toml"
        shared_manifest.write_text(shared_manifest.read_text()+'\n[dependencies]\nhelpers = { path = "../helpers" }\n')
        commit("dependency cycle");run(["git","tag","cycle"],repo)
        rejected_tag("cycle",b"dependency cycle")
        # An unlisted source cannot become a compiler input.
        selected2=selections(app)[0]
        root2=app/".meo/packages"/selected2["snapshot"]
        injected=root2/"helpers/src/helpers/injected.meo";injected.write_text("module helpers; public int64 surprise() { return 9; }")
        run([compiler,"build"],app,False);injected.unlink()
        assert hashlib.sha256(executable.read_bytes()).hexdigest()==binary
        # An active operation lease rejects a competing tool without touching inputs.
        lease=app/".meo/package.operation.lock"
        lease_before=lock.read_bytes()
        with lease.open("a+b") as held:
            held.seek(0);held.write(b"0");held.flush();held.seek(0)
            if os.name=="nt":
                import msvcrt
                msvcrt.locking(held.fileno(),msvcrt.LK_NBLCK,1)
            else:
                import fcntl
                fcntl.flock(held,fcntl.LOCK_EX|fcntl.LOCK_NB)
            run([compiler,"package","get","--locked","--offline"],app,False)
        assert lock.read_bytes()==lease_before
        # A missing explicitly selected shared tool cannot fall back to another resolver.
        env["MEO_PACKAGE_TOOL"]=str(work/"missing-tool")
        run([compiler,"package","get"],app,False)
        env["MEO_PACKAGE_TOOL"]=str(tool)
        # A persisted interrupted transaction blocks compilation, then recovers.
        original=(app/"meo.toml").read_text()
        journal='format = 1\nmanifest = "meo.toml"\nbefore = '+json.dumps(hashlib.sha256(original.encode()).hexdigest())+'\nafter = '+json.dumps(hashlib.sha256(original.encode()).hexdigest())+'\noriginal = '+json.dumps(original)+'\nhad_lock = true\nlock = '+json.dumps(lock.read_text())+'\nhad_graph = true\ngraph = '+json.dumps((app/"meo.lock").read_text())+'\n'
        journal+='lock_before = '+json.dumps(hashlib.sha256(lock.read_bytes()).hexdigest())+'\ngraph_before = '+json.dumps(hashlib.sha256((app/"meo.lock").read_bytes()).hexdigest())+'\n'
        (app/".meo/package-transaction.toml").write_text(journal)
        assert b"transaction pending" in run([compiler,"build"],app,False).stderr
        # Recovery refuses a conflicting source-lock edit and keeps the journal.
        locked_bytes=lock.read_bytes();lock.write_bytes(locked_bytes+b"# external edit\n")
        run([compiler,"package","get","--locked","--offline"],app,False)
        assert lock.read_bytes()==locked_bytes+b"# external edit\n" and (app/".meo/package-transaction.toml").exists()
        lock.write_bytes(locked_bytes)
        run([compiler,"package","get","--locked","--offline"],app)
        assert run([compiler,"run"],app).stdout.strip()==b"84"
        interrupted_stages=set()
        if args.cancel:
            # A blocked SSH transport is local and deterministic: no network or credentials.
            marker=work/"ssh-started";ssh=work/"blocked-ssh.py"
            ssh.write_text("import os,time\nfrom pathlib import Path\nPath("+repr(str(marker))+").write_text(str(os.getpid()))\ntime.sleep(120)\n")
            cancel_env=env.copy()
            cancel_env["GIT_SSH_COMMAND"]=shlex.quote(str(Path(sys.executable)).replace("\\","/"))+" "+shlex.quote(str(ssh).replace("\\","/"))
            before_cancel=[(app/name).read_bytes() for name in ("meo.toml","meo.sources.lock","meo.lock")]
            cancel_binary=hashlib.sha256(executable.read_bytes()).hexdigest()
            stages_before=set(Path(old_cache).glob(".stage-*"))
            cancelled=subprocess.Popen([str(compiler),"package","add","cancelled","--git","ssh://git@packages.invalid/blocked","--tag","v1"],cwd=app,env=cancel_env,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
            handle=None
            try:
                deadline=time.monotonic()+30
                while not marker.exists() and cancelled.poll() is None and time.monotonic()<deadline:time.sleep(.02)
                assert marker.exists(),"SSH child did not reach the cancellation gate"
                ssh_pid=int(marker.read_text())
                if os.name=="nt":
                    import ctypes
                    from ctypes import wintypes
                    kernel=ctypes.WinDLL("kernel32",use_last_error=True)
                    kernel.OpenProcess.argtypes=[wintypes.DWORD,wintypes.BOOL,wintypes.DWORD];kernel.OpenProcess.restype=wintypes.HANDLE
                    kernel.WaitForSingleObject.argtypes=[wintypes.HANDLE,wintypes.DWORD]
                    kernel.CloseHandle.argtypes=[wintypes.HANDLE]
                    handle=kernel.OpenProcess(0x00100000,False,ssh_pid);assert handle
                    cancelled.kill()
                else:cancelled.send_signal(signal.SIGTERM)
                out,err=cancelled.communicate(timeout=20)
                assert cancelled.returncode and b"ALARM" not in err and b"release failed" not in err,(out,err)
                if handle:assert kernel.WaitForSingleObject(handle,5000)==0,"SSH child survived tool termination"
                else:
                    deadline=time.monotonic()+5
                    while time.monotonic()<deadline:
                        try:os.kill(ssh_pid,0)
                        except ProcessLookupError:break
                        # A dead Linux descendant can await the host's init reaper.
                        state=Path("/proc")/str(ssh_pid)/"stat"
                        if state.exists() and ") Z " in state.read_text():break
                        time.sleep(.02)
                    else:raise AssertionError("SSH child survived cancellation")
            finally:
                if handle:kernel.CloseHandle(handle)
                if cancelled.poll() is None:cancelled.kill();cancelled.communicate(timeout=10)
            run([compiler,"package","get","--locked","--offline"],app)
            assert [(app/name).read_bytes() for name in ("meo.toml","meo.sources.lock","meo.lock")]==before_cancel
            assert hashlib.sha256(executable.read_bytes()).hexdigest()==cancel_binary
            interrupted_stages=set(Path(old_cache).glob(".stage-*"))-stages_before
            if os.name!="nt":assert not interrupted_stages,"graceful cancellation retained scratch data"
            print("PASS canceled transport reaps children, releases leases and recovers the project")
            ssh.write_text("import sys\nsys.stderr.write('private-credential-provider-secret')\nsys.exit(23)\n")
            failed=subprocess.run([str(compiler),"package","add","credential_fixture","--git","ssh://git@packages.invalid/private","--tag","v1"],cwd=app,env=cancel_env,capture_output=True,timeout=30)
            assert failed.returncode and b"Git failed" in failed.stderr and b"private-credential-provider-secret" not in failed.stdout+failed.stderr
            assert b"ALARM" not in failed.stderr and b"release failed" not in failed.stderr
            assert [(app/name).read_bytes() for name in ("meo.toml","meo.sources.lock","meo.lock")]==before_cancel
            assert hashlib.sha256(executable.read_bytes()).hexdigest()==cancel_binary
            print("PASS failed SSH credential provider cannot disclose captured secrets")
        # Exact revisions do not resolve a moved tag.
        run([compiler,"create","cli","exact"])
        exact=work/"exact";(exact/"src/exact/main.meo").write_text(APP.replace("module app;","module exact;"))
        run([compiler,"package","add","helpers","--git",URL,"--rev",first,"--subdir","helpers"],exact)
        assert selections(exact)[0]["commit"]==first and run([compiler,"run"],exact).stdout.strip()==b"42"
        # Git SHA-256 repositories and annotated tags use their actual object format.
        sha_repo=work/"sha256-repository";sha_repo.mkdir()
        run(["git","init","--template=","--object-format=sha256"],sha_repo)
        run([compiler,"create","package","helpers"],sha_repo)
        run(["git","add","."],sha_repo)
        identity=["-c","user.name=Meo Fixture","-c","user.email=fixture@example.invalid"]
        run(["git",*identity,"commit","-m","sha256 sources"],sha_repo)
        run(["git",*identity,"tag","-a","release","-m","annotated"],sha_repo)
        sha_url="https://packages.invalid/sha256-fixture"
        run(["git","config","--file",config,"url."+sha_repo.as_uri()+".insteadOf",sha_url])
        run([compiler,"create","cli","sha256_app"])
        sha_app=work/"sha256_app";(sha_app/"src/sha256_app/main.meo").write_text(APP.replace("module app;","module sha256_app;"))
        run([compiler,"package","add","helpers","--git",sha_url,"--tag","release","--subdir","helpers"],sha_app)
        assert len(selections(sha_app)[0]["commit"])==64 and run([compiler,"run"],sha_app).stdout.strip()==b"42"
        run([compiler,"create","package","utility"])
        run([compiler,"package","add","utility","--path","../utility"],app)
        run([compiler,"package","get","--locked","--offline"],app)
        assert run([compiler,"run"],app).stdout.strip()==b"84"
        # A pure Meo project works with no Meow installation or configuration.
        assert "MEOW_HOME" not in env
        if args.meow:
            sys.path.insert(0,str(ROOT/"meow/scripts"))
            from meow_pin import record
            run([compiler,"build"],ROOT/"meow")
            meow=ROOT/"meow/build"/("meow.exe" if os.name=="nt" else "meow")
            home=work/"meow-home";shutil.copytree(ROOT/"meow/catalogue",home/"catalogue");shutil.copytree(ROOT/"meow/templates",home/"templates");(home/"bootstrap").mkdir()
            host="windows-x64" if os.name=="nt" else "macos-arm64" if platform.system()=="Darwin" else "linux-x64"
            (home/"bootstrap/compiler-pin.json").write_text(json.dumps({"schema":1,"hosts":{host:record(compiler.parent,host)}}))
            env["MEOW_HOME"]=str(home);env["MEOW_CACHE"]=str(work/"compiler-cache")
            env["MEOW_PIN"]=str(home/"bootstrap/compiler-pin.json")
            env["MEO_TOOLCHAIN_ROOT"]=str(compiler.parent)
            if os.name != "nt":
                env["MEO_CLANG"]=env.get("MEO_CLANG") or shutil.which("clang") or "/usr/bin/clang"
            run([meow,"bootstrap","install",compiler.parent])
            run([meow,"create","cli","framework"])
            framework=work/"framework"
            (framework/"src/framework/main.meo").write_text(APP.replace("module app;","module framework;"))
            run([meow,"package","add","helpers","--git",URL,"--tag","v1","--subdir","helpers"],framework)
            assert run([meow,"run"],framework).stdout.strip()==b"84"
            run([meow,"package","get","--locked","--offline"],framework)
            run([meow,"build","--locked","--offline"],framework)
            assert json.loads(run([meow,"package","verify","--json"],framework).stdout)["sources"]==selections(app)
            run([meow,"package","verify"],framework)
            print("PASS Meow forwards to the same tool, source lock, cache and compiler graph")
        assert set(Path(old_cache).glob(".stage-*"))==interrupted_stages,"ordinary acquisition retained scratch staging"
        print("PASS shared Git acquisition, sibling closure, locked/offline/vendor restore, updates, tamper rejection, LSP and transactional preservation")

if __name__=="__main__":main()
