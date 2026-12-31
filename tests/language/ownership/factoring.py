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
extern "C" struct Record { int64 v_n as "n"; }
extern "C" void pair(c_in c_int v_a, c_in c_long v_b);
extern "C" void slots(c_inout c_ptr c_int v_a);
string nested(int64 v_n) { return `${v_n}`; }
void main() {
    NativeBuffer s_b = new NativeBuffer(8);
    s_b.resize(4);
    s_b.writeUtf8("a", 0, 0);
    print(s_b.readUtf8(0, 1));
    NativeView s_v = new NativeView(s_b, 0, 1);
    if (s_v.count() != 1) { print("bad view"); }
    Record v_r = Record(1);
    v_r.v_n = 42;
    Record v_copy = v_r;
    int64 v_other = 2;
    NativePtr v_p = null;
    int64 v_n = v_copy.v_n;
    unsafe { pair(v_n, v_other); slots(v_p); }
    print(`answer ${nested(v_r.v_n)}${"!"}`);
    int64? v_some = 7;
    int64? v_none = null;
    print(`${v_some}:${v_none}`);
}
'''
OUTPUT = 'a\nanswer 42!\n7:null'

INTRINSICS = '''import std.console {print};
import std.net;
enum Color : uint8 { Red, Blue static int64 twice(int64 v_n){return v_n * 2;} }
flags Access : uint8 { Read, Write }
class Server { static Map<int64, embed net.TcpStream> s_peers = new Map<int64, embed net.TcpStream>(); }
int64 skipped(){print("unexpected argument evaluation");return 0;}
void main(){
    print(Color.count);
    print(Color.count());
    print(Color.twice(21));
    Access v_flags = Access.Read | Access.Write;
    print(v_flags.has(Access.Read));
    print(v_flags.has(Access.none));
    NativeBuffer s_bytes = new NativeBuffer(8);
    print(Server.s_peers[1]?.readAsync(s_bytes, skipped(), 1, 1) ?? -1);
    print(Server.s_peers[1]?.writeAsync(s_bytes, skipped(), 1, 1) ?? -1);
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
public F forward(F v_fn) { return v_fn; }
''', encoding='utf8')
    for name, imported, alias, forward in (
            ('selective', 'import callbacks { F, forward };', 'F', 'forward'),
            ('qualified', 'import callbacks as cb;', 'cb.F', 'cb.forward'),
            ('local-later', '', 'F', 'forward')):
        later = ('alias F = int64 Function(); F forward(F v_f){return v_f;}'
                 if name == 'local-later' else '')
        program = f'''module factoring;
import std.console {{print}};
{imported}
void main() {{
    int64 v_n = 42;
    {alias} s_f = () {{ return v_n; }};
    {alias} w_f = s_f;
    {alias} v_f = {forward}(w_f);
    print(v_f() ?? -1);
}}
{later}
'''
        published = PublishedProject.publish(app, compiler, source, program, '42')
        check_lsp(compiler, app, source, program)
        if debug:
            from tests.tooling.debugger.debug_stepping_tests import StepSession
            line = next(i for i, s in enumerate(program.splitlines(), 1) if 'print(v_f()' in s)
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
            ('private', 'import callbacks as cb; void main(){cb.Hidden s_f=(){return 1;};}', 'private to module'),
            ('signature', 'import callbacks as cb; void main(){cb.F s_f=(){return true;};}', 'expected int64, got bool'),
            ('class-lambda', 'class Item {} void main(){Item s_i=(){return 1;};}', "expected 'new'")):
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
        cases = [*factoring_cases(), *rule_owner_cases()]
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
        unicode_line = 'void main(){string v_雪="😀";NativeBuffer s_b=new NativeBuffer(8);s_b.resize(true);}'
        unicode_source = prefix + unicode_line
        rows = check_lsp(compiler, app, source, unicode_source, 'expected int64, got bool')
        start = len(unicode_line[:unicode_line.index('true')].encode('utf-16-le')) // 2
        assert rows[0]['range'] == {'start': {'line': 1, 'character': start},
                                   'end': {'line': 1, 'character': start + 4}}, rows
        assert rows[0].get('code'), rows
        print('PASS runtime-argument diagnostic code and UTF-16 range after Unicode text')
        for line, marker, expected in (
                ('alias F=int64 Function();void main(){string v_雪="😀";F s_f=(){};}',
                 '()', 'must return int64'),
                ('void main(){string v_雪="😀";Task<int64> s_t=async {};}',
                 'async', 'must return int64'),
                ('flags F {A}void main(){string v_雪="😀";F v_f=F.A;v_f.has(true);}',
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
                                 prefix + replace_once(good, 'v_r.v_n = 42;', 'v_r.v_n = 43;'),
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
                             'void main(){NativeBuffer s_b=new NativeBuffer(8);'
                             's_b.resize(4);s_b.writeUtf8("a",0,0);F v_f=F.A;'
                             'if(E.count()!=2 || !v_f.has(F.A)){return;}'
                             'print(`${s_b.readUtf8(0,1)}:${42}`);}', encoding='utf8')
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
