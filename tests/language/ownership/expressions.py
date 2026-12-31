"""Ownership destinations, native validation and debug launch rollback in real projects."""
from pathlib import Path
import sys

if not __package__:
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import subprocess

from tests.language.expression_cases import expression_cases, lifetime_cases, ownership_cases
from tests.support.project import invoke, replace_once, evidence_directory
from tests.support.rollback import PublishedProject
from tests.support.allocations import audit_allocations, audit_compiler_cleanup

GOOD = '''import std.console { print };
alias F = int64 Function();
class Box { F e_f; }
void consume(F v_f) { print(v_f() ?? -1); }
void main() {
    int64 v_n = 42;
    F w_saved;
    {
        F s_f = () { return v_n; };
        F w_f = s_f;
        v_n = 99;
        consume(switch (v_n) { case 1 => w_f, default => w_f });
        w_saved = w_f;
        Box s_b = new Box();
        s_b.e_f.create(() { return v_n; });
        F w_old = s_b.e_f;
        s_b.e_f.create(() { return 7; });
        print(w_old() ?? -1);
        F v_new = s_b.e_f;
        print(v_new() ?? -1);
        s_b.e_f = null;
        if (v_new() != null) { print("callback survived clear"); }
    }
    print(w_saved() ?? -1);
    NativeBuffer s_bytes = new NativeBuffer(8);
    NativeView s_view = new NativeView(s_bytes, 0, 8);
}
'''

NATIVE = '''import std.console { print };
extern "C" c_int total(c_in c_int[] v_items, c_int v_count);
void main() {
    List<int64> s_items = new List<int64>();
    s_items.add(20); s_items.add(22);
    unsafe { print(total(s_items, 2)); }
}
'''


def imported_generics(app, compiler, src, prefix, debug_launches):
    """Resolve callable roles across module aliases and generic return summaries."""
    module = app / 'src/callbacks'
    module.mkdir()
    (module / 'api.meo').write_text('''module callbacks;
import std.console { print };
public alias F<T : value> = T Function();
public void consume<U : value>(F<int64> v_fn, U v_unused) { print(v_fn() ?? -1); }
public F<int64> identity<U : value>(F<int64> v_fn, U v_unused) { return v_fn; }
''', encoding='utf8')
    imports = prefix + 'import callbacks as cb;\n'
    template = '''void main() {
    int64 v_n = 42;
    cb.F<int64> s_f = () { return v_n; };
    cb.F<int64> w_f = s_f;
    cb.F<int64> v_f = s_f;
    @
}
'''
    good = imports + replace_once(template, '@', '''cb.consume<int64>(switch (v_n) {
        case 1 => w_f, default => v_f
    }, 1);
    cb.F<int64> v_forward = cb.identity<int64>(w_f, 1);
    cb.consume<int64>(v_forward, 1);''')
    prior = PublishedProject.publish(app, compiler, src, good, '42\n42')
    cases = [
        ('imported-store', imports + replace_once(template, '@', 'v_f = () { return v_n; };'),
         'capturing closure requires a strong local'),
        ('imported-switch', imports + replace_once(template, '@',
         'cb.consume<int64>(switch (v_n) { case 1 => w_f, default => s_f }, 1);'), 'strong argument'),
        ('imported-inline', imports + replace_once(template, '@',
         'cb.consume<int64>(() { return v_n; }, 1);'), 'capturing closure requires a strong local'),
        ('imported-return', good + '''cb.F<int64> bad(int64 v_n) {
    cb.F<int64> s_f = () { return v_n; };
    cb.F<int64> w_f = s_f;
    return cb.identity<int64>(w_f, 1);
}
''', 'expires on return'),
    ]
    for name, body, error in cases:
        src.write_text(body, encoding='utf8')
        prior.reject(name, error)
        if debug_launches:
            failed = invoke(app, compiler, 'debug', '--dap', status=1)
            if failed.stdout or error not in failed.stderr:
                raise RuntimeError((name, failed))
    prior.verify('42\n42')
    PublishedProject.publish(app, compiler, src, good, '42\n42')
    print('PASS imported callable aliases, generic forwarding, role checks and repair', len(cases))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', type=Path, required=True)
    parser.add_argument('--baseline', action='store_true')
    parser.add_argument('--debug-launches', action='store_true')
    parser.add_argument('--allocations', action='store_true')
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with evidence_directory(prefix='meo-expression-owners-') as temp:
        root = Path(temp)
        invoke(root, compiler, 'create', 'cli', 'owners')
        app = root / 'owners'
        src = app / 'src/owners/main.meo'
        (app / 'provider.h').write_text('#include <stdint.h>\nstatic int total(const int *p, int n) { int s=0; while(n--) s+=*p++; return s; }\n')
        with (app / 'meo.toml').open('a') as manifest:
            manifest.write('\n[native]\nsource = "provider.h"\n')
        prefix = 'module owners;\n'
        if args.baseline:
            for name, body, expected in ownership_cases():
                src.write_text(prefix + body, encoding='utf8')
                result = subprocess.run([str(compiler), 'check'], cwd=app, capture_output=True, text=True, timeout=60)
                print(name, result.returncode, result.stderr.strip(), flush=True)
            return
        good = GOOD
        if args.debug_launches:
            good = 'import std.filesystem as fs;\n' + replace_once(GOOD,
                'void main() {', 'void main() { fs.writeText("launched.txt", "phase41");')
        prior = PublishedProject.publish(app, compiler, src, prefix + good, '42\n-1\n7\n-1')
        marker = app / 'launched.txt'
        maps = {p: p.read_bytes() for p in (app / 'build').rglob('*')
                if p.is_file() and p not in prior.images}
        cases = list(ownership_cases())
        if args.debug_launches:
            invoke(app, compiler, 'debug', '--adapter-path')
            cases = list(expression_cases()) + list(lifetime_cases())
        for name, body, expected in cases:
            if marker.exists():
                marker.unlink()
            src.write_text(prefix + body, encoding='utf8')
            prior.reject(name, expected)
            if args.debug_launches:
                result = invoke(app, compiler, 'debug', '--dap', status=1)
                if result.stdout or expected not in result.stderr:
                    raise RuntimeError((name, result))
                if marker.exists():
                    raise RuntimeError(('executed stale debug image', name))
                for path, saved in maps.items():
                    if path.read_bytes() != saved:
                        raise RuntimeError(('changed source map', name, path))
        prior.verify('42\n-1\n7\n-1')
        repaired = prefix + replace_once(good, 'int64 v_n = 42;', 'int64 v_n = 43;')
        PublishedProject.publish(app, compiler, src, repaired, '43\n-1\n7\n-1')
        if args.debug_launches:
            from tests.tooling.debugger.debug_stepping_tests import StepSession
            line = next(i for i, text in enumerate(repaired.splitlines(), 1) if 'print(w_saved()' in text)
            session = StepSession(compiler, app, src, line)
            try:
                assert session.frames[0]['line'] == line, session.frames
                session.dap.response(session.dap.send('continue', {'threadId': session.thread}))
                assert session.dap.event('exited', timeout=60)['body']['exitCode'] == 0
                output = ''.join(m['body']['output'] for m in session.dap.history
                                 if m.get('event') == 'output' and m['body'].get('category') == 'stdout')
                assert [s for s in output.splitlines() if s] == ['43', '-1', '7', '-1'], output
            finally:
                session.close()
        PublishedProject.publish(app, compiler, src, prefix + NATIVE, '42')
        imported_generics(app, compiler, src, prefix, args.debug_launches)
        if args.allocations:
            valid = root / 'valid.meo'
            valid.write_text(GOOD, encoding='utf8')
            rejected = []
            for name, body, _ in ownership_cases():
                path = root / (name + '.meo')
                path.write_text(body, encoding='utf8')
                rejected.append(path)
            audit_allocations(root, compiler, valid, '42\n-1\n7\n-1')
            audit_compiler_cleanup(root, compiler, valid, *rejected)
        print('PASS ownership expression projects, rejection, rollback and repair', len(cases))


if __name__ == '__main__':
    main()
