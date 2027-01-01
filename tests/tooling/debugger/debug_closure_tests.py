"""Inspect closure owners, copied handles, capture snapshots and expiry using LLDB DAP."""
from pathlib import Path
import sys
if not __package__:
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == 'tests').parent))
import argparse
import json
import os
from tests.support.project import invoke, replace_once, evidence_directory
from tests.tooling.debugger.debug_stepping_tests import StepSession
from tests.tooling.debugger.debug_evaluate_tests import expect_value, expect_rejected, LEDGER

NATIVE = replace_once('static int fail_next;\nstatic void denyNext(void) { fail_next = 1; }\n' + LEDGER,
    'static void *recordCalloc(size_t n, size_t width) {',
    'static void *recordCalloc(size_t n, size_t width) {\n'
    '    if (fail_next) { fail_next = 0; ++events; return NULL; }')
NATIVE_PREFIX = '''extern "C" void checkpoint();
extern "C" void verifyPause();
extern "C" void denyNext();
'''

SOURCE = '''module closure_probe;
import std.console { print };
alias F = int64 Function();
void main() {
    F w_saved;
    int64 v_n = 42;
    {
        F s_owner = () {
            int64 v_capture = v_n;
            return v_capture;
        };
        F w_one = s_owner;
        F v_two = s_owner;
        w_saved = w_one;
        v_n = 99;
        int64 v_answer = w_one() ?? -1;
        print(v_answer);
    }
    int64 v_after = w_saved() ?? -1;
    print(v_after);
}
'''

EDGES = '''module closure_edges;
import std.console { print };
alias F = int64 Function();
class Item { int64 read() { return 17; } }
class Box { F e_f; }
int64 one() { return 1; }
void main() {
    F w_bound;
    {
        Item s_item = new Item();
        w_bound = s_item.read;
        print(w_bound() ?? -1);
    }
    print(w_bound() ?? -1);
    int64 v_seed = 42;
    Box s_box = new Box();
    Box w_box = s_box;
    s_box.e_f.create(() {
        w_box?.e_f.create(() { return v_seed + 1; });
        int64 v_afterReplace = v_seed;
        return v_afterReplace;
    });
    F w_old = s_box.e_f;
    F v_named = one;
    int64 v_result = w_old() ?? -1;
    F v_new = s_box.e_f;
    int64 v_newResult = v_new() ?? -1;
    print(v_result);
    print(v_newResult);
    print(w_old() ?? -1);
    print(v_named() ?? -1);
    // failed replacement probe
}
'''


def edge_scenarios(compiler, root):
    invoke(root, compiler, 'create', 'cli', 'closure_edges')
    project = root / 'closure_edges'
    source = project / 'src/closure_edges/main.meo'
    program = EDGES
    for old, new in (
        ('import std.console { print };', 'import std.console { print };\n' + NATIVE_PREFIX),
        ('void main() {', 'void main() { unsafe { checkpoint(); }'),
        ('int64 v_afterReplace = v_seed;',
         'unsafe { checkpoint(); }\n        int64 v_afterReplace = v_seed;\n        unsafe { verifyPause(); }'),
        ('int64 v_result = w_old() ?? -1;',
         'unsafe { checkpoint(); }\n    int64 v_beforeInvoke = 0;\n    unsafe { verifyPause(); }\n'
         '    int64 v_result = w_old() ?? -1;'),
        ('int64 v_newResult = v_new() ?? -1;',
         'unsafe { checkpoint(); }\n    int64 v_beforeNew = 0;\n    unsafe { verifyPause(); }\n'
         '    int64 v_newResult = v_new() ?? -1;'),
        ('// failed replacement probe', '''unsafe { denyNext(); }
    try { s_box.e_f.create(() { return 999; }); }
    catch (OutOfMemoryException v_error) {}
    F v_preserved = s_box.e_f;
    print(v_preserved() ?? -1);'''),
    ):
        program = replace_once(program, old, new)
    # A native header shares the target allocator ledger used by the existing
    # debugger tests. The target itself injects failure; inspection stays read-only.
    (project / 'ledger.h').write_text(NATIVE, encoding='utf8')
    with (project / 'meo.toml').open('a') as manifest:
        manifest.write('\n[native]\nsource="ledger.h"\n')
    source.write_text(program, encoding='utf8')
    normal = invoke(project, compiler, 'run')
    assert normal.stdout.strip() == '17\n-1\n42\n43\n-1\n1\n43', normal
    def line(marker):
        return next(i for i, text in enumerate(program.splitlines(), 1) if marker in text)
    session = StepSession(compiler, project, source, line('int64 v_beforeInvoke ='))
    try:
        dap = session.dap
        frame = session.frames[0]['id']
        embedded = dap.response(dap.send('evaluate', {'frameId': frame, 'expression': 's_box.e_f', 'context': 'watch'}))
        assert embedded['success'] and '(embedded, parent #' in embedded['body']['result'], embedded
        handles = {r['name']: r for r in variables(session)}
        bound = dap.response(dap.send('variables', {'variablesReference': handles['w_bound']['variablesReference']}))['body']['variables']
        assert any(r['value'] == '<expired>' for r in bound), bound
        dap.response(dap.send('setBreakpoints', {'source': {'path': str(source)}, 'breakpoints': [
            {'line': line('int64 v_afterReplace =')}, {'line': line('int64 v_beforeNew =')}]}))
        session.step('continue')
        assert session.frames[0]['line'] == line('int64 v_afterReplace ='), session.frames
        expect_value(dap, session.frames[0]['id'], 'v_seed', '42', 'int64', 'watch')
        session.step('continue')
        assert session.frames[0]['line'] == line('int64 v_beforeNew ='), session.frames
        handles = {r['name']: r for r in variables(session)}
        for name, fragment in (('w_old', '<expired>'), ('v_new', '(weak live, parent #')):
            children = dap.response(dap.send('variables', {'variablesReference': handles[name]['variablesReference']}))['body']['variables']
            assert any(fragment in r['value'] for r in children), (name, children)
        dap.response(dap.send('continue', {'threadId': session.thread}))
        assert dap.event('exited', timeout=60)['body']['exitCode'] == 0
        output = ''.join(m['body']['output'] for m in dap.history if m.get('event') == 'output' and m['body'].get('category') == 'stdout')
        assert [s for s in output.splitlines() if s] == normal.stdout.splitlines(), output
    finally:
        session.close()
    print('PASS embedded replacement and failure rollback, nested captures, bound expiry, unchanged inspection allocations and final 0')


def variables(session):
    dap = session.dap
    scopes = dap.response(dap.send('scopes', {'frameId': session.frames[0]['id']}))['body']['scopes']
    scope = next(s for s in scopes if s['name'] == 'Locals')
    return dap.response(dap.send('variables', {'variablesReference': scope['variablesReference']}))['body']['variables']


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', type=Path, required=True)
    parser.add_argument('--observe', action='store_true')
    parser.add_argument('--allocations', action='store_true')
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    os.environ['MEO_DEBUG_OWNERSHIP'] = '1'
    with evidence_directory(prefix='meo-closure-debug-') as tmp:
        root = Path(tmp).resolve(strict=True)
        invoke(root, compiler, 'create', 'cli', 'closure_probe')
        project = root / 'closure_probe'
        source = project / 'src/closure_probe/main.meo'
        source.write_text(SOURCE, encoding='utf8')
        normal = invoke(project, compiler, 'run')
        assert normal.stdout.strip() == '42\n-1', normal
        session = StepSession(compiler, project, source, 16)
        try:
            dap = session.dap
            expect_value(dap, session.frames[0]['id'], 'v_n', '99', 'int64', 'watch')
            rows = variables(session)
            print('OWNER STOP', json.dumps(rows), flush=True)
            owner = next(r for r in rows if r['name'] == 's_owner')
            if not args.observe:
                assert owner.get('meoOwnership') == 'strong', owner
                assert '(strong, root)' in owner['value'], owner
                assert owner['variablesReference'], owner
                captures = dap.response(dap.send('variables', {'variablesReference': owner['variablesReference']}))['body']['variables']
                assert any(r['name'] == 'v_n' and r['value'] == '42' for r in captures), captures
                expect_value(dap, session.frames[0]['id'], 's_owner.v_n', '42', 'int64', 'watch')
                expect_value(dap, session.frames[0]['id'], 's_owner.v_n', '42', 'int64', 'hover')
                for name in ('w_one', 'v_two'):
                    handle = next(r for r in rows if r['name'] == name)
                    children = dap.response(dap.send('variables', {'variablesReference': handle['variablesReference']}))['body']['variables']
                    assert any(r['name'] == 'target' and '(weak live, root)' in r['value'] for r in children), children
                    identity = owner['value'].split('#', 1)[1].split(' ', 1)[0]
                    assert any('#' + identity + ' ' in r['value'] for r in children), children
            dap.response(dap.send('setBreakpoints', {'source': {'path': str(source)}, 'breakpoints': [{'line': 9}, {'line': 19}]}))
            session.step('continue')
            if not args.observe:
                assert not dap.response(dap.send('variables', {'variablesReference': owner['variablesReference']}))['success']
            assert session.frames[0]['line'] == 9, session.frames
            expect_value(dap, session.frames[0]['id'], 'v_n', '42', 'int64', 'watch')
            expect_rejected(dap, session.frames[0]['id'], 'w_saved()', 'not evaluated')
            session.step('continue')
            assert session.frames[0]['line'] == 19, session.frames
            expired = variables(session)
            print('EXPIRED STOP', json.dumps(expired), flush=True)
            if not args.observe:
                handle = next(r for r in expired if r['name'] == 'w_saved')
                children = dap.response(dap.send('variables', {'variablesReference': handle['variablesReference']}))['body']['variables']
                assert any(r['name'] == 'target' and r['value'] == '<expired>' for r in children), children
            dap.response(dap.send('continue', {'threadId': session.thread}))
            assert dap.event('exited', timeout=60)['body']['exitCode'] == 0
            output = ''.join(m['body']['output'] for m in dap.history if m.get('event') == 'output' and m['body'].get('category') == 'stdout')
            assert [line for line in output.splitlines() if line] == normal.stdout.splitlines(), output
        finally:
            session.close()
        print('PASS live closure owner, captures, copied handles and expiry')
        if not args.observe:
            edge_scenarios(compiler, root)
            if args.allocations:
                from tests.support.allocations import audit_allocations
                raw = root / 'replacement.meo'
                raw.write_text(replace_once(EDGES, 'module closure_edges;\n', ''), encoding='utf8')
                audit_allocations(root, compiler, raw, '17\n-1\n42\n43\n-1\n1')


if __name__ == '__main__':
    main()
