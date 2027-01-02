"""Check concrete rule owners, consumer adapters and disposable negative controls."""
from pathlib import Path
import json
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'scripts'))
from check_architecture import TOKEN, definitions


# These are reviewed responsibilities, not error-format or fail-count baselines.
RETAINED = {
    'compiler/src/lowering/emit_c_methods.c': {
        'lower_enum_static_method': 'Required built-in EnumConversionError target declaration',
        'emit_c_lower_method_expression': 'Selected pointer/conversion/channel adapters and target representation',
    },
    'compiler/src/lowering/emit_c_builtin_receiver.c': {
        'emit_provider_error': 'Required provider exception adapter',
        'emit_c_runtime_index': 'Selected native runtime indexing representation',
        'emit_c_runtime_method': 'Selected native runtime materialization and worker adapters',
    },
    'compiler/src/lowering/emit_c_closure.c': {
        'emit_c_prepare_closure': 'Missing resolved lambda is an invalid internal input',
    },
    'compiler/src/core/analysis.c': {},
    'compiler/src/lowering/emit_c_suspension.c': {},
}

ADAPTERS = [
    ('compiler/src/core/analysis.c', 'cursor_members', 'receive_member_available', None),
    ('compiler/src/sema/sema_specialization.c', 'discover', 'require_received', None),
    ('compiler/src/sema/sema_arguments.c', 'require_explicit_reference', 'require_argument_role', r'EXPR_STRONG|EXPR_EMBEDDED'),
    ('compiler/src/sema/sema_capabilities.c', 'require_argument_ownership', 'require_argument_role', None),
    ('compiler/src/frontend/parser_generic_validation.c', 'validate_type_argument', 'validate_generic_value_storage', r'receive_payload'),
    ('compiler/src/frontend/parser_generic_validation.c', 'validate_generic_layout', 'validate_generic_value_storage', None),
    ('compiler/src/sema/sema_collection_calls.c', 'discover_set_arguments', 'require_argument_ownership', r'ownership|EXPR_STRONG|EXPR_EMBEDDED'),
    ('compiler/src/lowering/emit_c_methods.c', 'lower_enum_static_method', 'require_enum_static_intrinsic', r'e\s*->\s*(?:arguments|type_arguments|weak_access)'),
    ('compiler/src/lowering/emit_c_builtin_receiver.c', 'buffer_range', 'require_ready_buffer', r'(?:first|buffer)\s*->\s*(?:kind|type|runtime_type)'),
    ('compiler/src/lowering/emit_c_closure.c', 'emit_c_prepare_closure', 'analyze_closure', r'lambda\s*->\s*closure_signature'),
    ('compiler/src/core/analysis.c', 'cursor_access', 'member_access_reason', r'(?:name\s*\[|restricted|access_class\s*\()'),
    ('compiler/src/core/analysis.c', 'cursor_access', 'protected_receiver_accessible', r'is_subclass\s*\('),
    ('compiler/src/core/analysis.c', 'cursor_members', 'receiver_allows_methods', None),
    ('compiler/src/core/analysis.c', 'cursor_members', 'base_method_scope', None),
    ('compiler/src/core/analysis.c', 'cursor_members', 'base_method_callable', None),
    ('compiler/src/sema/sema_inference.c', 'bind_call_arguments', 'meo_argument_slot', None),
    ('driver/lsp/lsp_cursor.c', 'applicable', 'meo_argument_slot', r'(?:named_parameter|parameters\s*\[[^]]*\]\s*\.\s*named)'),
    ('driver/lsp/lsp_cursor.c', 'applicable', 'meo_type_arity_matches', r'generics\s*!='),
    ('compiler/src/codegen/c/emit_c_debug.c', 'debug_binding_ownership', 'is_native_pointer', r'\bNATIVE_(?:CONST_)?PTR\b'),
    ('compiler/src/lowering/emit_c_suspension.c', 'emit_c_note_native', 'native_requires_atomic_safe', r'->\s*atomic_safe'),
]


def inspect(files, registry):
    bodies = {}
    for path, text in files.items():
        bodies[path] = {name: body for name, _, body in definitions(TOKEN.sub(' ', text))}
    audited = {row['audit_group'] for row in registry['rules'] if row['audit_group'].startswith('D')}
    assert audited == {'D%02d' % n for n in range(1, 63)}, 'unclassified audit group'
    ids = set()
    for row in registry['rules']:
        assert row['classification'] in {'shared-owner', 'shared-kernel-or-distinct-facts'}, row
        for decision in row['decisions']:
            assert decision['id'] not in ids, 'duplicate decision identity'
            ids.add(decision['id'])
            owner = decision['owner']
            if owner.get('kind') == 'macro':
                assert re.search(r'^#define\s+' + owner['symbol'] + r'\b', files[owner['file']], re.M), ('missing fact vocabulary', owner)
            else:
                assert owner['symbol'] in bodies.get(owner['file'], {}), ('missing owner', owner)
            assert len(decision['facts']) > 30, ('missing fact-stage contract', decision)
        for test in row['tests']:
            assert (ROOT / test).is_file(), ('missing regression', test)
    body = bodies['compiler/src/sema/sema_collection_calls.c']['discover_set_arguments']
    for operand in ('other', 'destination'):
        assert f'require_argument_ownership({operand});' in body, ('missing Set operand', operand)
    for path, allowed in RETAINED.items():
        for name, body in bodies[path].items():
            if re.search(r'\bfail\s*\(', body):
                assert name in allowed, ('unclassified consumer decision', path, name)
    for path, name, owner, denied in ADAPTERS:
        body = bodies[path][name]
        assert re.search(r'\b' + owner + r'\s*\(', body), ('missing owner adapter', path, name)
        if denied:
            # A consumer can stage operands. It cannot diagnose/filter source
            # policy directly from those fields instead of using its owner.
            for condition in re.finditer(r'\bif\s*\(([^{};]*)\)\s*(?:\{\s*)?(?:fail\s*\(|return\s+[01]\s*;)', body):
                assert not re.search(denied, condition[1]), ('independent consumer predicate', path, name)
    plan = TOKEN.sub(' ', files['compiler/src/codegen/c/library_plan.c'])
    assert not re.search(r'\b(?:fprintf|fputs|fwrite|fopen|system|popen)\s*\(', plan), 'target planner performs output/host IO'
    assert '->' not in TOKEN.sub(' ', files['compiler/src/types/argument_slots.h']).split('meo_argument_slot')[0], 'AST state in slot schema'


def main():
    files = {p.relative_to(ROOT).as_posix(): p.read_text(encoding='utf8')
             for tree in ('compiler/src', 'driver/lsp', 'driver/debug') for p in (ROOT / tree).rglob('*')
             if p.suffix in ('.c', '.h')}
    registry = json.loads((ROOT / 'compiler/rules/owners.json').read_text(encoding='utf8'))
    inspect(files, registry)
    path = 'compiler/src/sema/sema_collection_calls.c'
    for operand in ('other', 'destination'):
        marker = f'require_argument_ownership({operand});'
        changed = dict(files)
        changed[path] = files[path].replace(marker, '')
        try:
            inspect(changed, registry)
        except AssertionError as error:
            assert 'missing Set operand' in str(error), error
        else:
            raise AssertionError('missing operand escaped: ' + operand)
    mutations = [
        (path, '    require_argument_ownership(other);',
         '    if (other->ownership) fail("duplicate role decision");'),
        ('compiler/src/lowering/emit_c_methods.c', '    Function *method = resolve_enum_static_method(e, enumeration);',
         '    if (e->arguments) fail("independent shape decision");\n'),
        ('driver/lsp/lsp_cursor.c', 'static int applicable(Cursor *c, const MeoCursorItem *item, unsigned *active) {',
         '\n    if (item->parameters[0].named) return 0;\n'),
    ]
    for path, marker, addition in mutations:
        changed = dict(files)
        assert changed[path].count(marker) == 1, marker
        changed[path] = changed[path].replace(marker, marker + '\n' + addition)
        try:
            inspect(changed, registry)
        except AssertionError as error:
            assert 'independent consumer predicate' in str(error), error
        else:
            raise AssertionError('independent rule mutation escaped: ' + path)
    changed = dict(files)
    path = 'compiler/src/lowering/emit_c_builtin_receiver.c'
    changed[path] += '\nvoid unclassified_policy(void) { fail("new source rule"); }\n'
    try:
        inspect(changed, registry)
    except AssertionError as error:
        assert 'unclassified consumer decision' in str(error), error
    else:
        raise AssertionError('unclassified decision mutation escaped')
    print('PASS rule ownership registry and negative controls', len(registry['rules']))


if __name__ == '__main__':
    main()
