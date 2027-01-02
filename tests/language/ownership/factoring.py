"""Shared source contracts, imported callables and publication in real projects."""
from pathlib import Path
import argparse
import subprocess
import sys

if not __package__:
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == 'tests').parent))

from tests.language.expression_cases import factoring_cases, rule_owner_cases
from tests import TESTS
from tests.support.project import evidence_directory, invoke, replace_once
from tests.support.rollback import PublishedProject
from tests.support.allocations import audit_allocations, audit_compiler_cleanup
from tests.tooling.lsp.lsp_feature_tests import LspClient, test_uri

HEADER = '''#ifndef MEO_PHASE42_PROVIDER_H
#define MEO_PHASE42_PROVIDER_H
#include <stdint.h>
struct Record { int64_t n; };
static void pair(const int *a, const long *b) {}
static void slots(int **a) {}
static void alias_slots(int **a, long **b) {}
static void owned(int **a) {}
#endif
'''

GOOD = '''import std.console { print };
extern "C" struct Record { int64 nValue as "n"; }
extern "C" void pair(c_in c_int aValue, c_in c_long bValue);
extern "C" void slots(c_inout c_ptr c_int aValue);
string nested(int64 nValue) { return `${nValue}`; }
void main() {
    own NativeBuffer bOwner = new NativeBuffer(8);
    bOwner.resize(4);
    bOwner.writeUtf8("a", 0, 0);
    print(bOwner.readUtf8(0, 1));
    own NativeView v = new NativeView(bOwner, 0, 1);
    if (v.count() != 1) { print("bad view"); }
    Record rValue = Record(1);
    rValue.nValue = 42;
    Record copyValue = rValue;
    int64 otherValue = 2;
    NativePtr p = null;
    int64 nValue = copyValue.nValue;
    unsafe { pair(nValue, otherValue); slots(p); }
    print(`answer ${nested(rValue.nValue)}${"!"}`);
    own Map<int64, int64> values = new Map<int64, int64>();
    values[0] = 7;
    print(`${values[0] ?? 0}:${values[1] ?? -1}`);
}
'''
OUTPUT = 'a\nanswer 42!\n7:-1'

INTRINSICS = '''import std.console {print};
import std.net;
enum Color : uint8 { Red, Blue static int64 twice(int64 nValue){return nValue * 2;} }
flags Access : uint8 { Read, Write }
class Server { static own Map<int64, embed net.TcpStream> peers = new Map<int64, embed net.TcpStream>(); }
int64 skipped(){print("unexpected argument evaluation");return 0;}
void main(){
    print(Color.count);
    print(Color.count());
    print(Color.twice(21));
    Access flagsValue = Access.Read | Access.Write;
    print(flagsValue.has(Access.Read));
    print(flagsValue.has(Access.none));
    own NativeBuffer bytesOwner = new NativeBuffer(8);
    print(Server.peers[1]?.readAsync(bytesOwner, skipped(), 1, 1) ?? -1);
    print(Server.peers[1]?.writeAsync(bytesOwner, skipped(), 1, 1) ?? -1);
}
'''


def check_lsp(compiler, app, source, text, expected=None):
    client = LspClient([str(compiler), 'lsp', '--stdio'], cwd=app)
    try:
        client.request('initialize', {'rootUri': test_uri(app), 'capabilities': {}})
        client.send_notification('initialized', {})
        client.send_notification('textDocument/didOpen', {'textDocument': {
            'uri': test_uri(source), 'version': 1, 'languageId': 'meo', 'text': text}})
        result = client.notification('textDocument/publishDiagnostics')['params']['diagnostics']
        if (expected and (not result or expected not in result[0]['message'])) or (not expected and result):
            raise RuntimeError(('valid imported alias editor diagnostics', result))
        client.request('shutdown')
        client.send_notification('exit', {})
        assert client.wait_exit() == 0, client.stderr
        return result
    finally:
        client.close()


def reject_launch(compiler, app, expected, saved):
    marker = app / 'launched.txt'
    marker.unlink(missing_ok=True)
    failed = invoke(app, compiler, 'debug', '--dap', status=1)
    assert not failed.stdout and expected in failed.stderr, failed
    assert not marker.exists(), 'executed a stale image'
    assert all(path.read_bytes() == data for path, data in saved.items()), 'changed debug artifacts'


def aliases(compiler, app, source, debug):
    provider = app / 'src/callbacks/alias.meo'
    provider.parent.mkdir()
    provider.write_text('''module callbacks;
public alias F = int64 Function();
alias Hidden = int64 Function();
public F forward(F fnValue) { return fnValue; }
''', encoding='utf8')
    for name, imported, alias, forward in (
            ('selective', 'import callbacks { F, forward };', 'F', 'forward'),
            ('qualified', 'import callbacks as cb;', 'cb.F', 'cb.forward'),
            ('local-later', '', 'F', 'forward')):
        later = ('alias F = int64 Function(); F forward(F f){return f;}'
                 if name == 'local-later' else '')
        program = f'''module factoring;
import std.console {{print}};
{imported}
void main() {{
    int64 nValue = 42;
    own {alias} fOwner = () {{ return nValue; }};
    weak {alias} fView = fOwner;
    {alias} f = {forward}(fView);
    print(f() ?? -1);
}}
{later}
'''
        published = PublishedProject.publish(app, compiler, source, program, '42')
        check_lsp(compiler, app, source, program)
        if debug:
            from tests.tooling.debugger.debug_stepping_tests import StepSession
            line = next(i for i, s in enumerate(program.splitlines(), 1) if 'print(f()' in s)
            session = StepSession(compiler, app, source, line)
            try:
                assert session.frames[0]['line'] == line
                session.dap.response(session.dap.send('continue', {'threadId': session.thread}))
                assert session.dap.event('exited', timeout=60)['body']['exitCode'] == 0
            finally:
                session.close()
            # A successful debug launch republishes the debug profile. Freeze
            # those bytes before testing subsequent rejected compilations.
            published = PublishedProject(app, compiler, app / 'build' / ('factoring' + compiler.suffix))
    for name, body, error in (
            ('private', 'import callbacks as cb; void main(){own cb.Hidden fOwner=(){return 1;};}', 'private to module'),
            ('signature', 'import callbacks as cb; void main(){own cb.F fOwner=(){return true;};}', 'expected int64, got bool'),
            ('class-lambda', 'class Item {} void main(){own Item i=(){return 1;};}', "expected 'new'")):
        text = 'module factoring;\n' + body
        source.write_text(text, encoding='utf8')
        published.reject('alias-' + name, error)
        check_lsp(compiler, app, source, text, error)
        if debug:
            saved = {p: p.read_bytes() for p in (app / 'build').rglob('*') if p.is_file()}
            reject_launch(compiler, app, error, saved)
    published.verify('42')
    PublishedProject.publish(app, compiler, source, program, '42')
    print('PASS imported selective/qualified and later local callable aliases, editor and CLI repair')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', type=Path, required=True)
    parser.add_argument('--debug-launches', action='store_true')
    parser.add_argument('--allocations', action='store_true')
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with evidence_directory(prefix='meo-factoring-café-') as temp:
        invoke(temp, compiler, 'create', 'cli', 'factoring')
        app = temp / 'factoring'
        source = app / 'src/factoring/main.meo'
        (app / 'provider.h').write_text(HEADER, encoding='utf8')
        with (app / 'meo.toml').open('a') as manifest:
            manifest.write('\n[native]\nsource = "provider.h"\nheaders = ["provider.h"]\n')
        good = GOOD
        if args.debug_launches:
            good = 'import std.filesystem as fs;\n' + replace_once(good, 'void main() {',
                    'void main() { fs.writeText("launched.txt", "phase42");')
            invoke(app, compiler, 'debug', '--adapter-path')
        prefix = 'module factoring;\n'
        prior = PublishedProject.publish(app, compiler, source, prefix + good, OUTPUT)
        saved = {p: p.read_bytes() for p in (app / 'build').rglob('*') if p.is_file()}
        cases = [*factoring_cases(), *rule_owner_cases(),
                 ('copy-const', 'void main() { NativeConstPtr p = null; own NativeBuffer b = new NativeBuffer(1); '
                  'unsafe { p.copyFromBuffer(b, 0, 0, 1, 1); } }', 'NativeConstPtr cannot copy into native memory'),
                 ('copy-unsafe', 'void main() { NativePtr p = null; own NativeBuffer b = new NativeBuffer(1); '
                  'p.copyToBuffer(b, 0, 0, 1, 1); }', 'copyToBuffer requires an unsafe block'),
                 ('set-arity', 'void main() { own Set<int64> a = new Set<int64>(); a.union(&a); }',
                  'expects a set and a destination set'),
                 ('list-arity', 'class Leaf {} void main() { own List<embed Leaf> a = new List<embed Leaf>(); '
                  'a.removeAt(); }', "'removeAt' expects one argument"),
                 ('list-replace', 'class Leaf {} void main() { own List<embed Leaf> a = new List<embed Leaf>(); '
                  'a.replaceAt(0); }', 'expects an index and a value'),
                 ('range-int8', 'void main() { int8 number = 128; }', 'int8 literal is out of range'),
                 ('range-int8-negative', 'void main() { int8 number = -129; }', 'int8 literal is out of range'),
                 ('clear-child', 'class Leaf {} class Parent { embed Leaf leaf = new Leaf(); } '
                  'void main() { own Parent parent = new Parent(); parent.leaf = null; }',
                  "embedded field 'leaf' cannot be cleared")]
        for name, body, expected in cases:
            source.write_text(prefix + body, encoding='utf8')
            prior.reject(name, expected)
            check_lsp(compiler, app, source, prefix + body, expected)
            if args.debug_launches:
                reject_launch(compiler, app, expected, saved)
        # Reuse the late-specialization counterexamples through every project
        # consumer; raw emit-only fixtures do not establish check/LSP parity.
        for name in ('late', 'virtual'):
            fixture = TESTS / 'language/collections/invalid' / ('reject_iteration_flow_' + name + '.meo')
            program = prefix + fixture.read_text(encoding='utf8')
            expected = 'expected non-null int64, got nullable int64'
            source.write_text(program, encoding='utf8')
            prior.reject('cursor-' + name, expected)
            check_lsp(compiler, app, source, program, expected)
            if args.debug_launches:
                reject_launch(compiler, app, expected, saved)
        print('PASS late-specialized and virtual cursor proofs across CLI, LSP and rollback')
        unicode_line = 'void main(){string 雪="😀";own NativeBuffer bOwner=new NativeBuffer(8);bOwner.resize(true);}'
        unicode_source = prefix + unicode_line
        rows = check_lsp(compiler, app, source, unicode_source, 'expected int64, got bool')
        start = len(unicode_line[:unicode_line.index('true')].encode('utf-16-le')) // 2
        assert rows[0]['range'] == {'start': {'line': 1, 'character': start},
                                   'end': {'line': 1, 'character': start + 4}}, rows
        assert rows[0].get('code'), rows
        print('PASS runtime-argument diagnostic code and UTF-16 range after Unicode text')
        for line, marker, expected in (
                ('alias F=int64 Function();void main(){string 雪="😀";own F fOwner=(){};}',
                 '()', 'must return int64'),
                ('void main(){string 雪="😀";own Task<int64> t=async {};}',
                 'async', 'must return int64'),
                ('flags F {A}void main(){string 雪="😀";F f=F.A;f.has(true);}',
                 'true', 'expected F, got bool')):
            rows = check_lsp(compiler, app, source, prefix + line, expected)
            begin = line.rindex(marker)
            offset = len(line[:begin].encode('utf-16-le')) // 2
            width = 1 if marker == '()' else len(marker)
            assert rows[0]['range'] == {'start': {'line': 1, 'character': offset},
                                       'end': {'line': 1, 'character': offset + width}}, rows
            assert rows[0].get('code'), rows
        print('PASS closure, task and flags diagnostic spans after Unicode text')
        prior.verify(OUTPUT)
        PublishedProject.publish(app, compiler, source,
                                 prefix + replace_once(good, 'rValue.nValue = 42;', 'rValue.nValue = 43;'),
                                 OUTPUT.replace('42', '43'))
        aliases(compiler, app, source, args.debug_launches)
        PublishedProject.publish(app, compiler, source, prefix + INTRINSICS,
                                 '2\n2\n42\ntrue\ntrue\n-1\n-1')
        check_lsp(compiler, app, source, prefix + INTRINSICS)
        print('PASS enum property/call, declared static method, flags and offline stream short circuit')
        if args.allocations:
            valid = temp / 'valid.meo'
            # Probe the portable template/buffer path without a provider resolver.
            valid.write_text('import std.console {print}; enum E {A,B} flags F {A,B} '
                             'void main(){own NativeBuffer bOwner=new NativeBuffer(8);'
                             'bOwner.resize(4);bOwner.writeUtf8("a",0,0);F f=F.A;'
                             'if(E.count()!=2 || !f.has(F.A)){return;}'
                             'print(`${bOwner.readUtf8(0,1)}:${42}`);}', encoding='utf8')
            rejected = []
            for name, body, _ in cases:
                path = temp / (name + '.meo')
                path.write_text(body, encoding='utf8')
                rejected.append(path)
            audit_allocations(temp, compiler, valid, 'a:42')
            audit_compiler_cleanup(temp, compiler, valid, *rejected)
        print('PASS factoring source rules, profiles, rollback and repair', len(cases))


if __name__ == '__main__':
    main()
