"""Real-project Meow bootstrap, pin, retention and compiler-delegation regressions."""
import argparse
import hashlib
import json
import os
import platform
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'meow/scripts'))
from meow_pin import record
sys.path.insert(0,str(ROOT))
from tests.support.compiler import toolchain


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', required=True, type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    host = 'windows-x64' if os.name == 'nt' else 'macos-arm64' if platform.system() == 'Darwin' else 'linux-x64'
    meow = ROOT / 'meow/build' / ('meow.exe' if os.name == 'nt' else 'meow')
    env = os.environ.copy()
    # This test installs and corrupts a private pin under MEOW_HOME.
    env.pop('MEOW_PIN', None)
    if os.name == 'nt':
        env['MEO_TOOLCHAIN_ROOT'] = str(compiler.parent)
    else:
        env['MEO_CLANG'] = os.environ.get('MEO_CLANG') or shutil.which('clang') or '/usr/bin/clang'
    parent = ROOT / 'dist/meow-tests' if os.name == 'nt' else Path(tempfile.gettempdir()) / 'meow-tests'
    parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='Meow space β-', dir=parent) as tmp:
        work = Path(tmp).resolve()
        assert work.is_relative_to(parent.resolve())
        home = work / 'home'
        home.mkdir()
        shutil.copytree(ROOT / 'meow/catalogue', home / 'catalogue')
        shutil.copytree(ROOT / 'meow/templates', home / 'templates')
        (home / 'bootstrap').mkdir()
        pin_path = home / 'bootstrap/compiler-pin.json'
        selected = record(compiler.parent, host)

        def pin(data):
            pin_path.write_text(json.dumps({'schema': 1, 'hosts': {host: data}}), encoding='utf-8')

        pin(selected)
        env['MEOW_HOME'] = str(home)
        env['MEOW_CACHE'] = str(work / 'cache')

        def run(program, argv, cwd=work, ok=True):
            result = subprocess.run([str(program), *map(str, argv)], cwd=cwd, env=env,
                                    capture_output=True, timeout=300)
            if (result.returncode == 0) != ok:
                raise RuntimeError((argv, result.returncode, result.stdout, result.stderr))
            if b'cleanup failed' in result.stderr or b'ALARM' in result.stderr:
                raise RuntimeError(result.stderr)
            return result.stdout.decode('utf-8').replace('\r\n', '\n')

        def status():
            return json.loads(run(meow, ['bootstrap', 'status']))

        def bounded():
            cache = work / 'cache'
            dirs = [x for x in cache.iterdir() if x.is_dir()]
            assert len(dirs) <= 2 and not any(x.name.startswith('.stage-') for x in dirs), dirs

        run(compiler, ['build'], ROOT / 'meow')
        assert 'bootstrap' in run(meow, ['--help'])
        assert not (work / 'cache').exists(), 'help started a bootstrap provider'
        run(meow, ['doctor'], ok=False)
        missing = subprocess.run([str(meow), 'bootstrap', 'install', str(work/'missing-seed')],
                                 cwd=work, env=env, capture_output=True, timeout=30)
        assert missing.returncode != 0 and b'host code ' in missing.stderr, missing.stderr
        run(meow, ['bootstrap', 'install', compiler.parent])
        assert status()['active'] == selected['id']
        run(meow, ['doctor'])
        bounded()

        # Required regression route: a real meo create cli project and actual build/run.
        run(compiler, ['create', 'cli', 'probe'])
        project = work / 'probe'
        run(meow, ['build'], project)
        assert run(meow, ['run'], project) == 'Hello, world!\n'
        source = project / 'src/probe/main.meo'
        projection = '''module probe;
import std.console { print };
class Person { int64 number = 42; }
void show(weak Person person) { print(person?.number ?? -1); }
void main() {
    own Person person = new Person();
    weak Person observer = &person;
    show(&person);
}
'''
        source.write_text(projection, encoding='utf-8')
        assert run(meow, ['run'], project) == '42\n'
        source.write_text(projection.replace('show(&person)', 'show(&observer)'), encoding='utf-8')
        run(meow, ['build'], project, ok=False)
        source.write_text('module probe;\nimport std.console;\nimport std.process;\nimport std.filesystem;\nvoid main() { console.print(process.argumentOr(0, "missing")); console.print(filesystem.readText("marker.txt")); }\n', encoding='utf-8')
        (project / 'marker.txt').write_text('caller cwd', encoding='utf-8')
        assert run(meow, ['run', '--', 'space \" and Unicode β'], project) == 'space \" and Unicode β\ncaller cwd\n'
        output = project / 'build' / ('probe.exe' if os.name == 'nt' else 'probe')
        previous = hashlib.sha256(output.read_bytes()).hexdigest()
        source.write_text('module probe; void main() { missing(); }', encoding='utf-8')
        run(meow, ['run'], project, ok=False)
        assert hashlib.sha256(output.read_bytes()).hexdigest() == previous

        run(meow, ['create', 'cli', 'owned'])
        owned = work / 'owned'
        assert (owned / 'meow.toml').is_file() and not (owned / 'meo.toml').exists()
        assert run(meow, ['run'], owned).endswith('Hello, world!\n')
        run(meow, ['create', 'package', 'utility'])
        assert (work / 'utility/meow.toml').is_file()
        run(meow, ['check'], work / 'utility')
        assert 'kind = "package"' in (work / 'utility/.meow/backend/meo.toml').read_text()
        run(meow, ['build'], work / 'utility')
        for suffix in ('.dll', '.so', '.dylib'):
            assert not list((work / 'utility').rglob('*' + suffix))
        run(meow, ['create', 'cli', 'owned'], ok=False)

        run(meow, ['create', 'c-library', 'calc'])
        bundle = Path(run(meow, ['build'], work/'calc').strip())
        header = bundle/'calc.h'
        assert header.is_file()
        library = bundle/'calc.dll' if os.name=='nt' else bundle/('libcalc.dylib' if platform.system()=='Darwin' else 'libcalc.so')
        assert library.is_file()
        consumer = bundle/'consumer.c'
        consumer.write_text('#include "calc.h"\nint main(void){meo_context *ctx=0;int64_t value=0;if(meo_p4_calc_context_create(&ctx)!=MEO_OK)return 1;int status=meo_p4_calc_add(ctx,19,23,&value);int drop=meo_p4_calc_context_destroy(ctx);return status||drop||value!=42;}\n',encoding='utf-8')
        for language in ['c','c++']:
            client=bundle/('consumer_'+language.replace('+','p')+('.exe' if os.name=='nt' else ''))
            flags=[] if os.name=='nt' else ['-Wl,-rpath,'+str(bundle)]
            cc=toolchain(compiler)
            result=subprocess.run([*map(str,cc),'-x',language,str(consumer),'-x','none',str(library),*flags,'-o',str(client)],cwd=work,env=env,capture_output=True,timeout=90)
            if result.returncode:raise RuntimeError((result.stdout,result.stderr))
            run(client,[],bundle)

        config=work/'calc/meow.toml'
        config.write_text(config.read_text(encoding='utf-8')+'artifact = "c-source"\n',encoding='utf-8')
        exported=Path(run(meow,['build','--debug'],work/'calc').strip())
        assert exported.suffix=='.meoc' and (exported/'program.c').is_file()
        assert (exported/'source.meodbg.json').is_file()
        source_consumer=work/'source_consumer.c'
        source_consumer.write_text(consumer.read_text(encoding='utf-8'),encoding='utf-8')
        source_client=work/('source_consumer.exe' if os.name=='nt' else 'source_consumer')
        source_flags=['-DMEO_LIBRARY_RUNTIME','-I',str(exported),'-I',str(compiler.parent/'stdlib')]
        if os.name!='nt':source_flags+=['-lm','-pthread']
        if platform.system()=='Linux':source_flags+=['-ldl']
        built_source=subprocess.run([*map(str,toolchain(compiler)),*source_flags,str(exported/'program.c'),str(source_consumer),'-o',str(source_client)],cwd=work,env=env,capture_output=True,timeout=90)
        if built_source.returncode:raise RuntimeError((built_source.stdout,built_source.stderr))
        run(source_client,[])
        print('PASS Meow source-artifact projection uses the shared package builder and debug map',flush=True)

        # Malformed pin and modified installed compiler reject before delegation.
        pin_path.write_text('{"schema":1,"schema":2}', encoding='utf-8')
        run(meow, ['doctor'], ok=False)
        pin(selected)
        cached = work / 'cache' / selected['id'] / selected['executable']
        with cached.open('ab') as out:
            out.write(b'corrupt')
        run(meow, ['run'], owned, ok=False)
        cached.write_bytes(compiler.read_bytes())
        if os.name != 'nt':
            cached.chmod(0o755)

        for extra in [cached.parent/'unrelated.txt',cached.parent/'stdlib/hash/src/hash/unpinned.meo']:
            extra.write_text('preserve unknown input',encoding='utf-8')
            run(meow,['doctor'],ok=False)
            assert extra.read_text()=='preserve unknown input'
            extra.unlink()
        run(meow,['doctor'])

        # Three fixture generations prove bounded retention and switching rollback.
        original = selected
        for index in range(1, 4):
            seed = work / ('seed' + str(index))
            seed.mkdir()
            shutil.copy2(compiler, seed / compiler.name)
            shutil.copytree(compiler.parent / 'stdlib', seed / 'stdlib')
            # Different complete bundle identities without invalidating Mach-O signatures.
            with (seed / 'stdlib/.meo-stdlib').open('ab') as out:
                out.write(('fixture-generation-' + str(index)).encode())
            selected = record(seed, host, compiler.parent)
            old = status()['active']
            pin(selected)
            if index==2:
                before_retirement=status()
                foreign=work/'cache'/before_retirement['rollback']/'unrelated.txt'
                foreign.write_text('preserve before retirement',encoding='utf-8')
                run(meow,['bootstrap','install',seed],ok=False)
                assert status()==before_retirement and foreign.read_text()=='preserve before retirement'
                bounded()
                foreign.unlink()
            run(meow, ['bootstrap', 'install', seed])
            current = status()
            assert current['active'] == selected['id'] and current['rollback'] == old
            bounded()
        pin(original)
        run(meow, ['bootstrap', 'install', compiler.parent])
        bounded()
        run(meow, ['doctor'])

        # Recover an abandoned, owned staging tree and reject unknown cache contents.
        orphan = work / 'cache' / ('.stage-' + 'a' * 32)
        orphan.mkdir()
        (orphan / 'leftover').write_text('owned scratch', encoding='utf-8')
        status()
        assert not orphan.exists()
        stranger = work / 'cache/unrelated.txt'
        stranger.write_text('keep', encoding='utf-8')
        run(meow, ['doctor'], ok=False)
        assert stranger.read_text() == 'keep'
        stranger.unlink()
        run(meow, ['doctor'])

        # New profiles, templates and nested typed commands need no Meow rebuild.
        profile_file = home / 'catalogue/targets.toml'
        profile_file.write_text(profile_file.read_text() + '\n[[targets]]\nid = "lab-host"\nsummary = "Independent profile"\nbackend = "meo"\narguments = []\n', encoding='utf-8')
        profiles = json.loads(run(meow, ['targets']))
        assert [item['id'] for item in profiles['targets']] == ['host', 'lab-host']
        run(meow, ['build', '--target', 'lab-host'], owned)
        run(meow, ['build', '--target', 'missing'], owned, ok=False)
        templates = home / 'catalogue/templates.toml'
        templates.write_text(templates.read_text() + '\n[[templates]]\nid = "lab-cli"\nkind = "cli"\nbackend_template = "cli"\n', encoding='utf-8')
        run(meow, ['create', 'lab-cli', 'lab_project'])
        assert run(meow, ['run'], work/'lab_project') == 'Hello, world!\n'

        run(compiler, ['create', 'cli', 'provider_tool'])
        tool_project = work / 'provider_tool'
        tool_source = tool_project / 'src/provider_tool/main.meo'
        tool_source.write_text('module provider_tool; import std.console; import std.process; void main() { console.print(process.argumentOr(0, "")); console.print(process.argumentOr(1, "")); }', encoding='utf-8')
        run(compiler, ['build'], tool_project)
        tool = (tool_project/'build'/('provider_tool.exe' if os.name=='nt' else 'provider_tool')).resolve()
        extra = home/'commands.toml'
        extra.write_text('schema = 1\n[[commands]]\nname = "acme inspect"\nsummary = "Independent command"\naction = "provider"\nexecutable = ' + json.dumps(tool.as_posix()) + '\n[[commands.options]]\nname = "format"\ntype = "enum"\nrequired = true\nvalues = ["json", "text"]\n', encoding='utf-8')
        env['MEOW_COMMANDS'] = str(extra)
        assert 'acme inspect' in run(meow, ['help'])
        assert run(meow, ['acme','inspect','--format','json']) == '--format\njson\n'
        run(meow, ['acme','inspect','--format','invalid'], ok=False)
        assert '--format' in run(meow, ['acme','inspect','--help'])
        described = json.loads(run(meow, ['commands', '--json']))
        custom = [item for item in described['commands'] if item['name']=='acme inspect'][0]
        assert custom['options'] == [{'name':'format','type':'enum'}]
        extra.write_text('schema=1\n[[commands]]\nname="build"\nsummary="collision"\naction="provider"\n',encoding='utf-8')
        run(meow, ['help'], ok=False)
        env['MEOW_NO_EXTENSIONS'] = '1'
        assert 'build' in run(meow, ['help'])
        env.pop('MEOW_NO_EXTENSIONS')
        env.pop('MEOW_COMMANDS')
        print('PASS Meow real projects, pinned compiler, tamper rejection, promotions, bounded cleanup and recovery')


if __name__ == '__main__':
    main()
