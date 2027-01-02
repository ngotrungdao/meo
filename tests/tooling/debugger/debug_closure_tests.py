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
    weak F saved;
    int64 nValue = 42;
    {
        own F ownerData = () {
            int64 captureValue = nValue;
            return captureValue;
        };
        weak F oneView = ownerData;
        F twoValue = ownerData;
        saved = oneView;
        nValue = 99;
        int64 answerValue = oneView() ?? -1;
        print(answerValue);
    }
    int64 afterValue = saved() ?? -1;
    print(afterValue);
}
'''

EDGES = '''module closure_edges;
import std.console { print };
alias F = int64 Function();
class Item { int64 read() { return 17; } }
class Box { embed F fChild; constructor() { this.fChild.create(() { return 0; }); } }
int64 one() { return 1; }
void main() {
    weak F boundView;
    {
        own Item itemOwner = new Item();
        boundView = itemOwner.read;
        print(boundView() ?? -1);
    }
    print(boundView() ?? -1);
    int64 seedValue = 42;
    own Box boxOwner = new Box();
    weak Box boxView = &boxOwner;
    boxOwner.fChild.create(() {
        boxView?.fChild.create(() { return seedValue + 1; });
        int64 afterReplace = seedValue;
        return afterReplace;
    });
    weak F oldView = boxOwner.fChild;
    F namedValue = one;
    int64 resultValue = oldView() ?? -1;
    F newValue = boxOwner.fChild;
    int64 newResult = newValue() ?? -1;
    print(resultValue);
    print(newResult);
    print(oldView() ?? -1);
    print(namedValue() ?? -1);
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
        ('int64 afterReplace = seedValue;',
         'unsafe { checkpoint(); }\n        int64 afterReplace = seedValue;\n        unsafe { verifyPause(); }'),
        ('int64 resultValue = oldView() ?? -1;',
         'unsafe { checkpoint(); }\n    int64 beforeInvoke = 0;\n    unsafe { verifyPause(); }\n'
         '    int64 resultValue = oldView() ?? -1;'),
        ('int64 newResult = newValue() ?? -1;',
         'unsafe { checkpoint(); }\n    int64 beforeNew = 0;\n    unsafe { verifyPause(); }\n'
         '    int64 newResult = newValue() ?? -1;'),
        ('// failed replacement probe', '''unsafe { denyNext(); }
    try { boxOwner.fChild.create(() { return 999; }); }
    catch (OutOfMemoryException errorValue) {}
    F preserved = boxOwner.fChild;
    print(preserved() ?? -1);'''),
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
    session = StepSession(compiler, project, source, line('int64 beforeInvoke ='))
    try:
        dap = session.dap
        frame = session.frames[0]['id']
        embedded = dap.response(dap.send('evaluate', {'frameId': frame, 'expression': 'boxOwner.fChild', 'context': 'watch'}))
        assert embedded['success'] and '(embedded, parent #' in embedded['body']['result'], embedded
        handles = {r['name']: r for r in variables(session)}
        bound = dap.response(dap.send('variables', {'variablesReference': handles['boundView']['variablesReference']}))['body']['variables']
        assert any(r['value'] == '<expired>' for r in bound), bound
        dap.response(dap.send('setBreakpoints', {'source': {'path': str(source)}, 'breakpoints': [
            {'line': line('int64 afterReplace =')}, {'line': line('int64 beforeNew =')}]}))
        session.step('continue')
        assert session.frames[0]['line'] == line('int64 afterReplace ='), session.frames
        expect_value(dap, session.frames[0]['id'], 'seedValue', '42', 'int64', 'watch')
        session.step('continue')
        assert session.frames[0]['line'] == line('int64 beforeNew ='), session.frames
        handles = {r['name']: r for r in variables(session)}
        for name, fragment in (('oldView', '<expired>'), ('newValue', '(weak live, parent #')):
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
        root = Path(tmp)
        invoke(root, compiler, 'create', 'cli', 'closure_probe')
        project = root / 'closure_probe'
        source = project / 'src/closure_probe/main.meo'
        source.write_text(SOURCE, encoding='utf8')
        normal = invoke(project, compiler, 'run')
        assert normal.stdout.strip() == '42\n-1', normal
        session = StepSession(compiler, project, source, 16)
        try:
            dap = session.dap
            expect_value(dap, session.frames[0]['id'], 'nValue', '99', 'int64', 'watch')
            rows = variables(session)
            print('OWNER STOP', json.dumps(rows), flush=True)
            owner = next(r for r in rows if r['name'] == 'ownerData')
            if not args.observe:
                assert owner.get('meoOwnership') == 'strong', owner
                assert '(strong, root)' in owner['value'], owner
                assert owner['variablesReference'], owner
                captures = dap.response(dap.send('variables', {'variablesReference': owner['variablesReference']}))['body']['variables']
                assert any(r['name'] == 'nValue' and r['value'] == '42' for r in captures), captures
                expect_value(dap, session.frames[0]['id'], 'ownerData.nValue', '42', 'int64', 'watch')
                expect_value(dap, session.frames[0]['id'], 'ownerData.nValue', '42', 'int64', 'hover')
                for name in ('oneView', 'twoValue'):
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
            expect_value(dap, session.frames[0]['id'], 'nValue', '42', 'int64', 'watch')
            expect_rejected(dap, session.frames[0]['id'], 'saved()', 'not evaluated')
            session.step('continue')
            assert session.frames[0]['line'] == 19, session.frames
            expired = variables(session)
            print('EXPIRED STOP', json.dumps(expired), flush=True)
            if not args.observe:
                handle = next(r for r in expired if r['name'] == 'saved')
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
