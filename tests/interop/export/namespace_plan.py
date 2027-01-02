"""Selected library analysis and both writers consume the same namespace plan."""
from pathlib import Path
import argparse
import sys

if not __package__:
    sys.path.append(str(Path(__file__).resolve().parents[3]))

from tests.support.project import evidence_directory, invoke
from tests.language.ownership.factoring import check_lsp


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve(strict=True)
    with evidence_directory('meo-namespace-café-') as work:
        invoke(work, compiler, 'create', 'cli', 'names')
        app = work / 'names'
        manifest = app / 'meo.toml'
        original = manifest.read_text(encoding='utf8')
        assert 'kind = "application"' in original, original
        manifest.write_text(original.replace('kind = "application"', 'kind = "library"'), encoding='utf8')
        source = app / 'src/names/main.meo'
        good = 'module names; export "C" int64 answer(){return 42;}\n'
        source.write_text(good, encoding='utf8')
        for args in [('check',), ('build',)]:
            invoke(app, compiler, *args)
        assert 'debug profile requires an application package' in invoke(
            app, compiler, 'build', '--debug', status=1).stderr
        saved = {p: p.read_bytes() for p in (app / 'build').rglob('*') if p.is_file()}
        cases = [
            ('main', 'void main(){}', 'standalone C libraries cannot define main'),
            ('lifecycle', 'extern "C" int64 conflict() as "meo_p5_names_context_create";',
             'external declaration conflicts with a C library lifecycle export'),
            ('duplicate', 'export "C" int64 same(){return 1;} export "C" int64 same(int64 nValue){return nValue;}',
             'duplicate C export'),
            ('typed', 'export "C" void fill(c_array_out weak List<int64> itemsView){} '
             'extern "C" int64 conflict() as "meo_p5_names_array_int64";',
             'external declaration conflicts with a typed array descriptor'),
            ('nested', 'export "C" void fill(c_array weak List<embed List<int32>> itemsView){} '
             'extern "C" int64 conflict() as "meo_p5_names_list_int32_view";',
             'external declaration conflicts with a nested array row descriptor'),
        ]
        for name, body, expected in cases:
            program = 'module names;\n' + body + '\n'
            source.write_text(program, encoding='utf8')
            messages = []
            for args in [('check',), ('build',)]:
                rejected = invoke(app, compiler, *args, status=1)
                assert expected in rejected.stderr, (name, args, rejected)
                messages.append(rejected.stderr)
                assert all(p.read_bytes() == data for p, data in saved.items()), name
            assert messages[0].splitlines()[0] == messages[1].splitlines()[0], messages
            assert 'debug profile requires an application package' in invoke(
                app, compiler, 'build', '--debug', status=1).stderr
            check_lsp(compiler, app, source, program, expected)
        source.write_text(good, encoding='utf8')
        check_lsp(compiler, app, source, good)
        invoke(app, compiler, 'check')
        invoke(app, compiler, 'build')
        # Repair the original CLI contract and exercise its real run path.
        manifest.write_text(original, encoding='utf8')
        source.write_text('module names; import std.console {print}; void main(){print(42);}', encoding='utf8')
        assert invoke(app, compiler, 'run').stdout.strip() == '42'
    print('PASS selected C namespace check/build/debug/LSP parity, rollback and CLI repair', len(cases))


if __name__ == '__main__':
    main()
