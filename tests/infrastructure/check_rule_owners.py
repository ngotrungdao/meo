"""Check concrete rule owners, consumer adapters and disposable negative controls."""
from pathlib import Path
from collections import defaultdict
from functools import lru_cache
import copy
import json
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'scripts'))
from check_architecture import TOKEN, definitions
from generate_meo_textmate import vocabulary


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
    **{'compiler/src/lowering/emit_c_' + file + '.c': dict.fromkeys(names.split(), reason)
       for file, names, reason in [
           ('callable', 'emit_c_callable_wrappers emit_c_lower_callable_call', 'Direct-only wrapper and weak result representation'),
           ('collections', 'emit_c_lowering_collection_operation', 'Resolved list dispatch, index and embedded construction'),
           ('exceptions', 'emit_c_lower_try', 'Resolved catch type'),
           ('expressions', 'lower_cast emit_c_lowering_lower', 'Cast adapter and destination-specific expression forms'),
           ('fields', 'emit_c_lowering_strong_collection_receiver require_struct_value', 'Collection storage and temporary presence'),
           ('functions', 'lower_function', 'Temporary output measurement'),
           ('list_stored', 'emit_c_lowering_stored_list', 'String list operation target'),
           ('operators', 'emit_c_lower_operator', 'Presence operand for fallback and comparison'),
           ('statement_bindings', 'emit_c_resource_callee emit_c_resource_call emit_c_lower_reply', 'Receiver, specialized transfer and verified reply'),
           ('statement_jumps', 'emit_c_statement_loop_jump', 'Resolved loop target'),
           ('strings', 'emit_c_conversion_result prepare_template', 'Conversion adapter and recursion limit'),
           ('switch', 'emit_c_switch_subject emit_c_switch_expression', 'Typed subject and result storage'),
       ]},
    'compiler/src/lowering/emit_c_suspension.c': {},
}

ADAPTERS = [
    # D35.1 and D35.2 describe distinct loads. Neither decides presence.
    ('compiler/src/lowering/emit_c_fields.c', 'emit_c_lower_field', 'require_struct_value', r'emit_c_lowering_nullable'),
    ('compiler/src/lowering/emit_c_fields.c', 'emit_c_native_element', 'require_struct_value', r'emit_c_lowering_nullable'),
    ('compiler/src/sema/sema_flow.c', 'raise_proofs', 'throw_errors', None),
    ('compiler/src/sema/sema_capabilities.c', 'require_resource_result', 'function_resource_eligible', None),
    ('compiler/src/sema/sema_capabilities.c', 'require_resource_parameter', 'function_resource_eligible', None),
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


@lru_cache(maxsize=1024)
def scan(text):
    # Keep policy spellings, stripping comments and other literals before
    # parsing braces. Cache only immutable source strings in this test process.
    def spelling(match):
        return {
            '"copyToBuffer"': 'COPY_TO_NAME', '"copyFromBuffer"': 'COPY_FROM_NAME',
            '"create"': 'CREATE_NAME', '"List<embed "': 'WATCH_LIST_NAME',
            "'_'": 'PRIVATE_MARKER',
        }.get(match[0], ' ')
    return {name: body for name, _, body in definitions(TOKEN.sub(spelling, text))}


def check_contracts(bodies, files, registry):
    contracts = registry['contracts']
    used = {d['owner'] for row in registry['rules'] for d in row['decisions']}
    assert used <= contracts.keys(), ('missing owner', used - contracts.keys())
    assert used == contracts.keys(), ('unused owner', contracts.keys() - used)
    callers = defaultdict(set)
    for path, functions in bodies.items():
        for name, body in functions.items():
            for target in set(re.findall(r'\b(\w+)\s*\(', body)) & used:
                if name != target:
                    callers[target].add(path + '#' + name)
    categories = vocabulary()
    for name, contract in contracts.items():
        path = contract['file']
        assert contract['stage'] == path.split('/')[2 if path.startswith('compiler/') else 1], ('wrong stage', name)
        if contract.get('kind') == 'macro':
            assert re.search(r'^#define\s+' + name + r'\b', files[path], re.M), ('missing fact vocabulary', name)
        else:
            assert name in bodies.get(path, {}), ('missing owner', name)
        if name.startswith('MEO_VOCABULARY_'):
            assert contract['generator'] == 'scripts/generate_meo_textmate.py#vocabulary'
            assert name[len('MEO_VOCABULARY_'):] in categories, ('missing grammar input', name)
            continue
        expected = contract.get('callers', [])
        assert expected and len(expected) == len(set(expected)), ('invalid caller list', name)
        assert set(expected) == callers[name], ('direct caller drift', name, set(expected) ^ callers[name])


def check_selection(bodies):
    # Detect local reclassification even if the legitimate call is still
    # present. Test every function so extracting a new helper cannot hide it.
    for path, functions in bodies.items():
        for name, body in functions.items():
            compact = re.sub(r'\s+', '', body)
            if 'COPY_FROM_NAME' in body or 'COPY_TO_NAME' in body:
                assert name == 'pointer_copy_operation', ('copy reclassification', path, name)
            if 'CREATE_NAME' in body and 'FIELD' in body:
                assert name == 'callable_create_syntax', ('create reclassification', path, name)
            if 'WATCH_LIST_NAME' in body:
                assert name == 'watch_shape', ('watch reclassification', path, name)
            # Object-file symbol decoration is independent of Meo visibility.
            if (path.startswith(('compiler/src/', 'driver/lsp/')) and
                    re.search(r'(?:name|text)\[0\]==PRIVATE_MARKER', compact)):
                assert name == 'meo_private_name', ('visibility reclassification', path, name)
            if '->virtual_root==' in compact and ('->generic_template' in compact or '->generic_origin' in compact):
                assert name == 'visit_dispatch_roots', ('dispatch reclassification', path, name)
            if all(op in body for op in ('COLLECTION_UNION', 'COLLECTION_DIFFERENCE', 'COLLECTION_INTERSECTION')):
                if '||' in compact and re.search(r'COLLECTION_(UNION|DIFFERENCE|INTERSECTION)\|\|', compact):
                    assert name == 'set_algebra', ('set reclassification', path, name)
            if path.endswith('/emit_c_collections.c') and 'operand' in body:
                assert not re.search(r'if\([^;{})]*(?:!operand\b|operand->next)', compact), ('list arity recheck', name)
            if name in ('check_reply_shape', 'reply_function'):
                assert 'weak_list(p->list_type)' not in compact and 'is_primitive_scalar(map->key)' not in compact, ('reply reclassification', name)
    # Preserve operand identity, not just presence of a call.
    validation = bodies['compiler/src/sema/sema_validation.c']
    assert 'operation==POINTER_COPY_FROM_BUFFER' in re.sub(r'\s+', '', validation['require_pointer_copy']), 'copy permission direction'
    emit = bodies['compiler/src/lowering/emit_c_methods.c']['emit_c_lower_method_expression']
    assert 'copy==POINTER_COPY_FROM_BUFFER?' in re.sub(r'\s+', '', emit), 'copy emission direction'
    for path, name, callback in (
        ('compiler/src/effects/sema_effects.c', 'sema_effects_check', 'prepare_dispatch_targets'),
        ('compiler/src/codegen/c/emit_c.c', 'emit_program', 'record_dispatch'),
    ):
        assert re.search(r'visit_dispatch_roots\s*\(\s*' + callback + r'\s*,', bodies[path][name]), ('dispatch visitor', name)
    roots = bodies['compiler/src/effects/sema_effects.c']['visit_dispatch_roots']
    assert re.findall(r'\bvisit\s*\(\s*(\w+)', roots) == ['method', 'function'], 'dispatch root coverage'


def check_syntax(files):
    frontend = 'compiler/src/frontend/'
    names = files[frontend + 'parser_names.c']
    reserved = names.split('static int reserved_name(', 1)[1].split('\n}', 1)[0]
    categories = set(vocabulary()) - {'OPERATORS', 'PUNCTUATION'}
    assert set(re.findall(r'MEO_VOCABULARY_(\w+)\(RESERVED\)', reserved)) == categories, 'keyword categories'
    assert '"' not in reserved, 'independent keyword list'
    lexer = files[frontend + 'lexer.c']
    for category in ('OPERATORS', 'PUNCTUATION'):
        assert 'MEO_VOCABULARY_' + category + '(MATCH)' in lexer, 'punctuation owner'
    lookup = files['compiler/src/symbols/sema_lookup.c']
    for family in ('COMPARISONS', 'MASKS', 'SHIFTS'):
        assert f'MEO_VOCABULARY_{family}(MATCH_OPERATOR)' in lookup, family
    assert 'strchr("=!<>' not in lookup, 'prefix comparison'
    assert 'MEO_RADICES(RADIX)' in lexer and '"xXbB' not in lexer, 'radix override'
    dest = files['compiler/src/sema/sema_destinations.c']
    assert 'if (!operand && !shift)' in dest, 'count influences left type'
    writer = files['compiler/src/lowering/emit_c_operators.c']
    assert not re.search(r'require_flags|flags_type|flags_mask|(?:count|rhs)\s*&\s*\d+', writer), 'bit policy in writer'
    assert 'meo_bit_operation(' in writer and 'meo_signed_bits(' in writer
    assert 'fixed_width_bit_result(' in files['compiler/src/sema/sema_finals.c']
    evaluator = files['driver/debug/debug_evaluate.c']
    assert evaluator.count('meo_identifier_end(') == 2 and 'evaluate_identifier_start' not in evaluator, 'watch scanner'
    rename = files['driver/lsp/lsp_rename.c']
    assert 'meo_valid_module_name(name)' in rename, 'rename validator'
    assert not re.search(r'(?:strcmp|equal)\(name,\s*"(?:try|final|own|weak|embed)"', rename), 'rename override'
    for path, source in files.items():
        if path.startswith(frontend) and path.endswith('.c'):
            assert not re.search(r'equal\([^,]+,\s*","\)\s*\)\s*advance\(', source), 'comma bypass'
    assert 'trailing comma is not allowed' in files[frontend + 'parser_internal.h'], 'comma owner'


def inspect(files, registry):
    check_syntax(files)
    assert registry['schema'] == 2
    bodies = {path: scan(text) for path, text in files.items()}
    audited = {row['audit_group'] for row in registry['rules'] if row['audit_group'].startswith('D')}
    assert audited == {'D%02d' % n for n in range(1, 63)}, 'unclassified audit group'
    ids = set()
    groups = set()
    for row in registry['rules']:
        assert row['audit_group'] not in groups and row['decisions'], ('invalid group', row['audit_group'])
        groups.add(row['audit_group'])
        assert row['classification'] in {'shared-owner', 'shared-kernel-or-distinct-facts'}, row
        for decision in row['decisions']:
            assert decision['id'] not in ids, 'duplicate decision identity'
            ids.add(decision['id'])
            assert len(decision['facts']) > 30, ('missing fact-stage contract', decision)
        for caller in row['consumers']:
            assert caller['symbol'] in bodies.get(caller['file'], {}), ('missing consumer', caller)
        assert row['tests'], row['audit_group']
        for test in row['tests']:
            assert (ROOT / test).is_file(), ('missing regression', test)
    body = bodies['compiler/src/sema/sema_collection_calls.c']['discover_set_arguments']
    for operand in ('other', 'destination'):
        assert f'require_argument_ownership({operand});' in body, ('missing Set operand', operand)
    assert re.search(r'other\s*=\s*e->arguments,\s*\*destination\s*=\s*other->next', body), 'swapped Set operands'
    delivery = bodies['driver/debug/debug_evaluate.c']['meo_debug_delivery']
    assert '*status = local->fields[0].c_name' in delivery and 'return &local->fields[1]' in delivery, 'receive mapping'
    for path in bodies:
        if path.startswith('compiler/src/lowering/') and path.endswith('.c'):
            allowed = RETAINED.get(path, {})
            assert set(allowed) <= bodies[path].keys(), ('stale lowering review', path)
        elif path in RETAINED:
            allowed = RETAINED[path]
        else:
            continue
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


    check_selection(bodies)
    check_contracts(bodies, files, registry)


def main():
    files = {p.relative_to(ROOT).as_posix(): p.read_text(encoding='utf8')
             for tree in ('compiler/src', 'compiler/include', 'driver') for p in (ROOT / tree).rglob('*')
             if p.suffix in ('.c', '.h')}
    registry = json.loads((ROOT / 'compiler/rules/owners.json').read_text(encoding='utf8'))
    inspect(files, registry)
    for path, old, new in (
        ('compiler/src/symbols/sema_lookup.c', 'return shift_operator(op);', 'return strchr("=!<>", *op) || shift_operator(op);'),
        ('compiler/src/frontend/lexer.c', 'MEO_RADICES(RADIX)', 'MEO_RADICES(RADIX) if (strchr("xXbB", *s)) return s;'),
        ('compiler/src/sema/sema_destinations.c', 'if (!operand && !shift)', 'if (!operand)'),
        ('compiler/src/lowering/emit_c_operators.c', 'if (bit_operator(text))', 'require_flags(type, text); if (bit_operator(text))'),
        ('compiler/src/lowering/emit_c_operators.c', 'if (bit_operator(text))', 'count = count & 63; if (bit_operator(text))'),
        ('compiler/src/frontend/parser_names.c', 'return type_of(name)', 'return equal(name, "try") || type_of(name)'),
        ('driver/lsp/lsp_rename.c', '!meo_valid_module_name(name)', '!meo_valid_module_name(name) || !strcmp(name, "final")'),
        ('driver/debug/debug_evaluate.c', 'meo_identifier_end(cursor)', 'private_scan(cursor)'),
        ('compiler/src/frontend/parser_expressions.c', 'if (!take(&probe, ","))', 'if (equal(probe.token.text, ",")) advance(&probe); if (!take(&probe, ","))'),
    ):
        assert old in files[path], old
        try:
            check_syntax({**files, path: files[path].replace(old, new)})
        except AssertionError:
            continue
        raise AssertionError('syntax override escaped: ' + path)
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
    for path, before, after, reason in (
        ('compiler/src/sema/sema_collection_calls.c', 'other = e->arguments, *destination = other->next',
         'destination = e->arguments, *other = destination->next', 'swapped Set operands'),
        ('compiler/src/sema/sema_flow.c', 'throw_errors(a, p, s->value, errors);', '', 'missing owner adapter'),
        ('compiler/src/sema/sema_capabilities.c', 'if (!function_resource_eligible(function))',
         'if (function->external)', 'missing owner adapter'),
        ('compiler/src/core/analysis.c', 'receive_member_available(', 'editor_filter(', 'missing owner adapter'),
        ('driver/debug/debug_evaluate.c', 'return &local->fields[1]', 'return &local->fields[0]', 'receive mapping'),
    ):
        assert before in files[path], before
        changed = dict(files)
        changed[path] = files[path].replace(before, after)
        try:
            inspect(changed, registry)
        except AssertionError as error:
            assert reason in str(error), error
        else:
            raise AssertionError('adapter mutation escaped: ' + path)
    for field, value, reason in (
        ('owner', 'missing_rule_owner', 'missing owner'),
        ('owner', 'meo_debug_delivery_received', 'unused owner'),
        ('consumer', 'obsolete_consumer', 'missing consumer'),
        ('id', 'receive-proof', 'duplicate decision identity'),
    ):
        altered = copy.deepcopy(registry)
        row = next(r for r in altered['rules'] if r['audit_group'] == 'meo_debug_delivery')
        if field == 'consumer':
            row['consumers'].append(dict(row['consumers'][0], symbol=value))
        elif field == 'id':
            row['decisions'][0]['id'] = value
        else:
            row['decisions'][0]['owner'] = value
        try:
            inspect(files, altered)
        except AssertionError as error:
            assert reason in str(error), error
        else:
            raise AssertionError('registry mutation escaped: ' + value)
    for path, marker, addition, reason in (
        ('compiler/src/lowering/emit_c_collections.c', '    if (indexed_creation) creation = operand->next;',
         'if (removing && (!operand || operand->next)) fail("redundant");', 'list arity recheck'),
        ('compiler/src/lowering/emit_c_methods.c', '    Type receiver_type = hint(e->left);',
         'if (equal(e->token.text, "copyFromBuffer")) return (Value){0};', 'copy reclassification'),
        ('compiler/src/sema/sema_replies.c', '    return 1;',
         'if (weak_list(p->list_type)) return 0;', 'reply reclassification'),
        ('compiler/src/effects/sema_effects.c', '    visit_dispatch_roots(prepare_dispatch_targets, NULL);',
         'if (m->generic_template && m->virtual_root == m) return;', 'dispatch reclassification'),
        ('compiler/src/sema/sema_collection_calls.c', '    if (set_algebra(op)) {',
         'if (op == COLLECTION_DIFFERENCE || op == COLLECTION_UNION || op == COLLECTION_INTERSECTION) return;', 'set reclassification'),
        ('compiler/src/sema/sema_specialization.c', '        Binding *create_field = callable_create_candidate(e);',
         'if (e->left->kind == FIELD && equal(e->token.text, "create")) return;', 'create reclassification'),
    ):
        assert marker in files[path], marker
        changed = dict(files)
        changed[path] = files[path].replace(marker, marker + '\\n' + addition)
        try:
            inspect(changed, registry)
        except AssertionError as error:
            assert reason in str(error), error
        else:
            raise AssertionError('retained-call mutation escaped: ' + reason)
    print('PASS rule ownership registry and negative controls', len(registry['rules']))


if __name__ == '__main__':
    main()
