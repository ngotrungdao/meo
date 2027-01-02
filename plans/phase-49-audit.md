# Phase 49 audit inventory

[Consolidation work order](phase-49.md) · [Current registry](../compiler/rules/owners.json)

This is a planning snapshot of the Phase 48 working tree. It is not another rule registry. The source index covers 180 files, including 84 compiler C translation units. The review spans compiler headers, analysis adapters, LSP, DAP and extension source. The work order covers adjacent contracts such as the VS Code grammar, native providers, runtime and package driver separately.

## Diagnostic review queue

A scan for a direct `fail("` on one line found 19 first string literals used in multiple compiler C files. The fallback operator is split into adjacent C literals. Locations refer to this snapshot. This scan misses indirect diagnostics, reformatted calls and silent filters. No entry by itself establishes a bug.

| First literal or message | Files and lines | Phase 49 review |
| --- | --- | --- |
| `%s '%s' does not match callable '%s'` | [sema_callable.c 296](../compiler/src/sema/sema_callable.c#L296), [sema_inference.c 530](../compiler/src/sema/sema_inference.c#L530) | Compare inferred and explicit signatures after substitution. Share callable compatibility. |
| `%s literal is out of range` | [sema_destinations.c 14](../compiler/src/sema/sema_destinations.c#L14), [sema_destinations.c 18](../compiler/src/sema/sema_destinations.c#L18), [emit_c_expressions.c 266](../compiler/src/lowering/emit_c_expressions.c#L266), [emit_c_expressions.c 272](../compiler/src/lowering/emit_c_expressions.c#L272), [emit_c_operators.c 151](../compiler/src/lowering/emit_c_operators.c#L151) | Keep shared numeric fit helpers. Trace expected width, negation and minimum literal handling. |
| `%s` | [sema_capabilities.c 255](../compiler/src/sema/sema_capabilities.c#L255), [parser_types.c 410](../compiler/src/frontend/parser_types.c#L410), [sema_iteration.c 131](../compiler/src/sema/sema_iteration.c#L131), [sema_iteration.c 644](../compiler/src/sema/sema_iteration.c#L644) | Generic forwarding format. Inspect the upstream cause at each site. Do not merge by text. |
| `'??' requires a nullable value on the left` | [sema_destinations.c 143](../compiler/src/sema/sema_destinations.c#L143), [emit_c_operators.c 33](../compiler/src/lowering/emit_c_operators.c#L33) | Source fallback legality and availability of a lowered presence flag are separate checks. |
| `Isolate<T> requires an isolate initializer` | [sema_callable.c 201](../compiler/src/sema/sema_callable.c#L201), [parser_expressions.c 156](../compiler/src/frontend/parser_expressions.c#L156), [parser_statements.c 211](../compiler/src/frontend/parser_statements.c#L211) | Compare declaration, expression and callable entry points for isolate construction. |
| `NativeResource returns require an internal top-level function or concrete class method` | [sema.c 462](../compiler/src/sema/sema.c#L462), [parser_declarations.c 160](../compiler/src/frontend/parser_declarations.c#L160), [emit_c_functions.c 289](../compiler/src/lowering/emit_c_functions.c#L289) | Trace early declarations, resolved eligibility and emission. Preserve early diagnostics. |
| `NativeView supports only count() and indexed byte access` | [sema_expressions.c 144](../compiler/src/sema/sema_expressions.c#L144), [sema_validation.c 562](../compiler/src/sema/sema_validation.c#L562) | Check getter, method and indexed access against one receiver capability list. |
| `ReceiveResult requires an initialized local` | [parser_statements.c 397](../compiler/src/frontend/parser_statements.c#L397), [parser_types.c 274](../compiler/src/frontend/parser_types.c#L274) | Unify source storage eligibility while preserving distinct parse sites. |
| `Task<T> requires an async initializer` | [parser_expressions.c 158](../compiler/src/frontend/parser_expressions.c#L158), [parser_statements.c 213](../compiler/src/frontend/parser_statements.c#L213) | Compare task initializer checks in statement and expression parsing. |
| `cannot interpolate %s` | [sema_validation.c 385](../compiler/src/sema/sema_validation.c#L385), [emit_c_strings.c 134](../compiler/src/lowering/emit_c_strings.c#L134) | Share interpolatable type eligibility. Keep output formatting separate. |
| `duplicate class '%s'` | [parser.c 156](../compiler/src/frontend/parser.c#L156), [sema_classes.c 242](../compiler/src/sema/sema_classes.c#L242) | Separate same-unit duplicate detection from cross-module collisions. |
| `duplicate interface '%s'` | [parser.c 177](../compiler/src/frontend/parser.c#L177), [sema_classes.c 266](../compiler/src/sema/sema_classes.c#L266) | Check namespace and declaration order before merging. |
| `duplicate method '%s'` | [sema_classes.c 324](../compiler/src/sema/sema_classes.c#L324), [sema_structs.c 103](../compiler/src/sema/sema_structs.c#L103) | Compare class and record method tables. Share the collision predicate only where identical. |
| `enum '%s' has no instance method '%s'` | [emit_c_methods.c 447](../compiler/src/lowering/emit_c_methods.c#L447), [sema_validation.c 512](../compiler/src/sema/sema_validation.c#L512) | Check user methods and built-ins with the same spelling, including flags. |
| `interpolation nesting limit exceeded` | [parser_expressions.c 51](../compiler/src/frontend/parser_expressions.c#L51), [parser_generics.c 138](../compiler/src/frontend/parser_generics.c#L138), [emit_c_strings.c 81](../compiler/src/lowering/emit_c_strings.c#L81) | Keep separate recursion budgets for scanning, parsing and emission. Verify exact boundaries. |
| `missing scalar formatter for %s` | [sema_expressions.c 77](../compiler/src/sema/sema_expressions.c#L77), [sema_specialization.c 214](../compiler/src/sema/sema_specialization.c#L214), [emit_c_strings.c 135](../compiler/src/lowering/emit_c_strings.c#L135) | Resolve formatter once per resolved specialization. Preserve missing-provider diagnostics. |
| `resource parameters require an internal function or concrete class method` | [sema.c 478](../compiler/src/sema/sema.c#L478), [parser_declarations.c 60](../compiler/src/frontend/parser_declarations.c#L60) | Trace external declarations and concrete method eligibility against the same signature rule. |
| `use a fallback before accessing a field of a nullable struct result` | [emit_c_fields.c 110](../compiler/src/lowering/emit_c_fields.c#L110), [emit_c_fields.c 191](../compiler/src/lowering/emit_c_fields.c#L191), [sema_flow.c 151](../compiler/src/sema/sema_flow.c#L151) | Distinguish a flow proof on a binding from a temporary with a runtime presence flag. |
| `user-defined indexing requires an explicit indexed clause` | [sema_lookup.c 737](../compiler/src/symbols/sema_lookup.c#L737), [sema_iteration.c 92](../compiler/src/sema/sema_iteration.c#L92) | Compare indexed access and iteration lookup using the same resolved indexing contract. |

## Source index

The registry names 32 files as owners and 40 as group consumers. An empty entry means no direct registry mapping. Helpers, generated tables, APIs and transport code can legitimately have none. A consumer group can cover several decisions. Phase 49 must trace the actual edges before assigning ownership.

To reproduce, enumerate the C, header and JavaScript files in the directories below, including pending source additions. Join registry decisions by owner file and group consumers by file. Count textual `fail(` occurrences allowing whitespace before the parenthesis. Counts include declarations and text in comments or generated content. Use them for triage only. Treat generated files as outputs and inspect their generators.

### compiler/include

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [compiler.h](../compiler/include/compiler.h) | — | — | 0 |
| [meo_debug_map.h](../compiler/include/meo_debug_map.h) | — | — | 0 |
| [meo_string_sink.h](../compiler/include/meo_string_sink.h) | — | — | 0 |

### compiler/src/core

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [analysis.c](../compiler/src/core/analysis.c) | — | receive-proof | 0 |
| [compiler_core_internal.h](../compiler/src/core/compiler_core_internal.h) | — | — | 0 |
| [compiler_internal.h](../compiler/src/core/compiler_internal.h) | — | — | 2 |
| [compiler_modules.c](../compiler/src/core/compiler_modules.c) | D01.policy | D01 | 57 |
| [compiler.c](../compiler/src/core/compiler.c) | — | D01 | 6 |
| [context/compiler_context.h](../compiler/src/core/context/compiler_context.h) | — | — | 0 |
| [suspension_graph.h](../compiler/src/core/suspension_graph.h) | — | — | 0 |

### compiler/src/source

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [source.c](../compiler/src/source/source.c) | — | — | 2 |

### compiler/src/frontend

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [generic_instances.c](../compiler/src/frontend/generic_instances.c) | — | — | 5 |
| [identifier_digits.h](../compiler/src/frontend/identifier_digits.h) | — | — | 0 |
| [lexer_vocabulary.h](../compiler/src/frontend/lexer_vocabulary.h) | 43.vocabulary.control, 43.vocabulary.declaration, 43.vocabulary.modifier, 43.vocabulary.literals, 43.vocabulary.operator_words, 43.vocabulary.types, 43.vocabulary.operators, 43.vocabulary.punctuation | — | 0 |
| [lexer.c](../compiler/src/frontend/lexer.c) | — | — | 1 |
| [parser_constraints.c](../compiler/src/frontend/parser_constraints.c) | D05.1 | D05, D06, D07 | 10 |
| [parser_declarations.c](../compiler/src/frontend/parser_declarations.c) | D05.2 | D05, D08, D09, D10, D11, D12, D13, D14 | 63 |
| [parser_enum.c](../compiler/src/frontend/parser_enum.c) | — | — | 13 |
| [parser_expressions.c](../compiler/src/frontend/parser_expressions.c) | D15.1, D16.1, D17.1 | D15, D16, D17 | 12 |
| [parser_external.c](../compiler/src/frontend/parser_external.c) | — | D12, D18 | 36 |
| [parser_generic_internal.h](../compiler/src/frontend/parser_generic_internal.h) | — | — | 0 |
| [parser_generic_validation.c](../compiler/src/frontend/parser_generic_validation.c) | D07.policy | receive-generic, D06, D07 | 12 |
| [parser_generics.c](../compiler/src/frontend/parser_generics.c) | D15.2 | D15, D19 | 20 |
| [parser_headers.c](../compiler/src/frontend/parser_headers.c) | — | — | 3 |
| [parser_internal.h](../compiler/src/frontend/parser_internal.h) | — | — | 1 |
| [parser_names.c](../compiler/src/frontend/parser_names.c) | — | — | 0 |
| [parser_statements.c](../compiler/src/frontend/parser_statements.c) | D05.3, D05.4, D05.5, D16.2, D17.2, D20.1 | D05, D11, D16, D17, D20, D21, D22, D23, D24, D25, D26, D27 | 35 |
| [parser_switch.c](../compiler/src/frontend/parser_switch.c) | — | — | 4 |
| [parser_types.c](../compiler/src/frontend/parser_types.c) | D05.6, D05.7, D05.8, D05.9, D11.policy, D20.2, D28.1 | D05, D20, D28, D29 | 23 |
| [parser.c](../compiler/src/frontend/parser.c) | D03.1, D04.1 | D03, D04 | 6 |

### compiler/src/symbols

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [sema_lookup.c](../compiler/src/symbols/sema_lookup.c) | D41.policy, D61.2, 43.member-access, 43.protected_receiver_accessible, 43.receiver_access_class, 43.receiver_allows_methods, 43.base_method_scope, 43.base_method_callable | D39, D41, D61, D62 | 66 |

### compiler/src/types

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [argument_slots.h](../compiler/src/types/argument_slots.h) | D06.policy, 43.argument-slots | — | 0 |
| [sema_types.c](../compiler/src/types/sema_types.c) | D09.policy, D12.policy | D09 | 6 |
| [type_storage.h](../compiler/src/types/type_storage.h) | — | — | 0 |

### compiler/src/sema

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [flow.h](../compiler/src/sema/flow.h) | — | — | 0 |
| [sema_arguments.c](../compiler/src/sema/sema_arguments.c) | — | argument-role, D22, D51, D53 | 25 |
| [sema_callable.c](../compiler/src/sema/sema_callable.c) | D16.3, D32.policy, D54.policy | D16, D32, D54 | 10 |
| [sema_capabilities.c](../compiler/src/sema/sema_capabilities.c) | receive-generic, argument-role, D02.policy, D22.policy, D22.admission, D28.2, D29.policy, D34.policy, D51.policy, D53.policy, D62.policy | argument-role, D28, D29 | 70 |
| [sema_classes.c](../compiler/src/sema/sema_classes.c) | D03.2, D04.2, D19.policy, D56.1 | D03, D04, D13, D19, D55, D56, D57 | 35 |
| [sema_collection_calls.c](../compiler/src/sema/sema_collection_calls.c) | — | argument-role | 8 |
| [sema_destinations.c](../compiler/src/sema/sema_destinations.c) | D33.4, D33.5, D42.2, D43.2 | D33, D42, D43, D44 | 10 |
| [sema_discovery.h](../compiler/src/sema/sema_discovery.h) | — | — | 0 |
| [sema_expressions.c](../compiler/src/sema/sema_expressions.c) | D50.2, D59.1, 43.stream-insert | D38, D39, D50, D58, D59, D60 | 19 |
| [sema_finals.c](../compiler/src/sema/sema_finals.c) | — | — | 28 |
| [sema_flow.c](../compiler/src/sema/sema_flow.c) | receive-proof, D35.3 | receive-proof, D35 | 3 |
| [sema_inference.c](../compiler/src/sema/sema_inference.c) | — | D22, D54 | 28 |
| [sema_internal.h](../compiler/src/sema/sema_internal.h) | — | — | 0 |
| [sema_iteration.c](../compiler/src/sema/sema_iteration.c) | D28.3, D28.4, D61.1, 43.cursor-errors, 43.cursor-snapshot | D28, D61 | 19 |
| [sema_lifetimes.c](../compiler/src/sema/sema_lifetimes.c) | — | — | 1 |
| [sema_paths.c](../compiler/src/sema/sema_paths.c) | — | — | 0 |
| [sema_replies.c](../compiler/src/sema/sema_replies.c) | — | — | 27 |
| [sema_specialization.c](../compiler/src/sema/sema_specialization.c) | D50.3, 43.proof-recheck | await-target, D36, D37, D45, D46, D47, D48, D50 | 9 |
| [sema_structs.c](../compiler/src/sema/sema_structs.c) | D56.2 | D12, D14, D27, D52, D55, D56, D57 | 13 |
| [sema_switch.c](../compiler/src/sema/sema_switch.c) | — | — | 15 |
| [sema_validation.c](../compiler/src/sema/sema_validation.c) | await-target, D08.policy, D10.policy, D13.policy, D14.policy, D18.policy, D21.policy, D23.policy, D24.policy, D25.policy, D26.policy, D27.policy, D30.policy, D31.policy, D36.policy, D37.policy, D38.policy, D39.policy, D40.policy, D44.policy, D45.policy, D46.policy, D47.policy, D48.policy, D49.2, D52.policy, D55.policy, D57.policy, D58.policy, D59.2, D60.policy, 43.enum-count, 43.flags-has, 43.stream-arguments | D21, D30, D31, D39, D40, D49, D53, D58, D59, D60, D62 | 126 |
| [sema.c](../compiler/src/sema/sema.c) | — | D08, D10, D18, D51, D52 | 124 |

### compiler/src/ownership

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [sema_resource_flow.c](../compiler/src/ownership/sema_resource_flow.c) | — | — | 1 |

### compiler/src/effects

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [sema_effects.c](../compiler/src/effects/sema_effects.c) | 43.native-effects, 43.readonly-helper | D02 | 14 |
| [sema_initialization.c](../compiler/src/effects/sema_initialization.c) | — | — | 2 |
| [sema_program.c](../compiler/src/effects/sema_program.c) | — | — | 4 |

### compiler/src/lowering

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [emit_c_assignment.c](../compiler/src/lowering/emit_c_assignment.c) | — | — | 0 |
| [emit_c_builtin_receiver.c](../compiler/src/lowering/emit_c_builtin_receiver.c) | — | D30, D31 | 3 |
| [emit_c_callable.c](../compiler/src/lowering/emit_c_callable.c) | — | — | 2 |
| [emit_c_closure.c](../compiler/src/lowering/emit_c_closure.c) | — | D32 | 1 |
| [emit_c_collections.c](../compiler/src/lowering/emit_c_collections.c) | — | — | 3 |
| [emit_c_construction.c](../compiler/src/lowering/emit_c_construction.c) | — | D22 | 0 |
| [emit_c_exceptions.c](../compiler/src/lowering/emit_c_exceptions.c) | — | — | 1 |
| [emit_c_expressions.c](../compiler/src/lowering/emit_c_expressions.c) | D33.1, D33.2 | D02, D22, D33, D34 | 7 |
| [emit_c_fields.c](../compiler/src/lowering/emit_c_fields.c) | D35.1, D35.2 | D35 | 3 |
| [emit_c_functions.c](../compiler/src/lowering/emit_c_functions.c) | — | D36, D37 | 2 |
| [emit_c_list_stored.c](../compiler/src/lowering/emit_c_list_stored.c) | — | — | 1 |
| [emit_c_literals.c](../compiler/src/lowering/emit_c_literals.c) | — | — | 0 |
| [emit_c_map_construction.c](../compiler/src/lowering/emit_c_map_construction.c) | — | — | 0 |
| [emit_c_map_operations.c](../compiler/src/lowering/emit_c_map_operations.c) | — | — | 0 |
| [emit_c_map.c](../compiler/src/lowering/emit_c_map.c) | — | — | 0 |
| [emit_c_methods.c](../compiler/src/lowering/emit_c_methods.c) | — | D34, D38, D39, D40, D41 | 4 |
| [emit_c_operators.c](../compiler/src/lowering/emit_c_operators.c) | D33.3, D42.1, D43.1 | D33, D42, D43 | 3 |
| [emit_c_statement_bindings.c](../compiler/src/lowering/emit_c_statement_bindings.c) | — | — | 4 |
| [emit_c_statement_control.c](../compiler/src/lowering/emit_c_statement_control.c) | — | — | 0 |
| [emit_c_statement_jumps.c](../compiler/src/lowering/emit_c_statement_jumps.c) | — | D23, D24, D25, D26, D44, D45, D46, D47 | 1 |
| [emit_c_statements.c](../compiler/src/lowering/emit_c_statements.c) | — | D48 | 0 |
| [emit_c_strings.c](../compiler/src/lowering/emit_c_strings.c) | D15.3, D49.1, D50.1 | D15, D49, D50 | 4 |
| [emit_c_suspension.c](../compiler/src/lowering/emit_c_suspension.c) | — | — | 0 |
| [emit_c_switch.c](../compiler/src/lowering/emit_c_switch.c) | — | — | 2 |
| [emit_c_values.c](../compiler/src/lowering/emit_c_values.c) | — | — | 0 |

### compiler/src/codegen

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [c/emit_c_assignment.h](../compiler/src/codegen/c/emit_c_assignment.h) | — | — | 0 |
| [c/emit_c_builtin.h](../compiler/src/codegen/c/emit_c_builtin.h) | — | — | 0 |
| [c/emit_c_callable.h](../compiler/src/codegen/c/emit_c_callable.h) | — | — | 0 |
| [c/emit_c_class.c](../compiler/src/codegen/c/emit_c_class.c) | — | — | 0 |
| [c/emit_c_class.h](../compiler/src/codegen/c/emit_c_class.h) | — | — | 0 |
| [c/emit_c_closure.h](../compiler/src/codegen/c/emit_c_closure.h) | — | — | 0 |
| [c/emit_c_debug.c](../compiler/src/codegen/c/emit_c_debug.c) | 43.native-debug-role | — | 20 |
| [c/emit_c_debug.h](../compiler/src/codegen/c/emit_c_debug.h) | — | — | 0 |
| [c/emit_c_dispatch.c](../compiler/src/codegen/c/emit_c_dispatch.c) | — | — | 0 |
| [c/emit_c_dispatch.h](../compiler/src/codegen/c/emit_c_dispatch.h) | — | — | 0 |
| [c/emit_c_exceptions.h](../compiler/src/codegen/c/emit_c_exceptions.h) | — | — | 0 |
| [c/emit_c_fields.h](../compiler/src/codegen/c/emit_c_fields.h) | — | — | 0 |
| [c/emit_c_functions.h](../compiler/src/codegen/c/emit_c_functions.h) | — | — | 0 |
| [c/emit_c_library.c](../compiler/src/codegen/c/emit_c_library.c) | — | — | 1 |
| [c/emit_c_library.h](../compiler/src/codegen/c/emit_c_library.h) | — | — | 0 |
| [c/emit_c_literals.h](../compiler/src/codegen/c/emit_c_literals.h) | — | — | 0 |
| [c/emit_c_lowering.h](../compiler/src/codegen/c/emit_c_lowering.h) | — | — | 0 |
| [c/emit_c_map_operations_internal.h](../compiler/src/codegen/c/emit_c_map_operations_internal.h) | — | — | 0 |
| [c/emit_c_map.h](../compiler/src/codegen/c/emit_c_map.h) | — | — | 0 |
| [c/emit_c_methods.h](../compiler/src/codegen/c/emit_c_methods.h) | — | — | 0 |
| [c/emit_c_names.c](../compiler/src/codegen/c/emit_c_names.c) | — | — | 1 |
| [c/emit_c_names.h](../compiler/src/codegen/c/emit_c_names.h) | — | — | 0 |
| [c/emit_c_operators.h](../compiler/src/codegen/c/emit_c_operators.h) | — | — | 0 |
| [c/emit_c_reply.c](../compiler/src/codegen/c/emit_c_reply.c) | — | — | 0 |
| [c/emit_c_reply.h](../compiler/src/codegen/c/emit_c_reply.h) | — | — | 0 |
| [c/emit_c_runtime.c](../compiler/src/codegen/c/emit_c_runtime.c) | — | — | 0 |
| [c/emit_c_runtime.h](../compiler/src/codegen/c/emit_c_runtime.h) | — | — | 0 |
| [c/emit_c_statement_internal.h](../compiler/src/codegen/c/emit_c_statement_internal.h) | — | — | 0 |
| [c/emit_c_statements.h](../compiler/src/codegen/c/emit_c_statements.h) | — | — | 0 |
| [c/emit_c_statics.c](../compiler/src/codegen/c/emit_c_statics.c) | — | — | 0 |
| [c/emit_c_statics.h](../compiler/src/codegen/c/emit_c_statics.h) | — | — | 0 |
| [c/emit_c_strings.h](../compiler/src/codegen/c/emit_c_strings.h) | — | — | 0 |
| [c/emit_c_struct.c](../compiler/src/codegen/c/emit_c_struct.c) | — | — | 0 |
| [c/emit_c_struct.h](../compiler/src/codegen/c/emit_c_struct.h) | — | — | 0 |
| [c/emit_c_switch.h](../compiler/src/codegen/c/emit_c_switch.h) | — | — | 0 |
| [c/emit_c_task_graph.h](../compiler/src/codegen/c/emit_c_task_graph.h) | — | — | 0 |
| [c/emit_c_types.c](../compiler/src/codegen/c/emit_c_types.c) | — | — | 2 |
| [c/emit_c_types.h](../compiler/src/codegen/c/emit_c_types.h) | — | — | 0 |
| [c/emit_c_values.h](../compiler/src/codegen/c/emit_c_values.h) | — | — | 0 |
| [c/emit_c.c](../compiler/src/codegen/c/emit_c.c) | — | — | 16 |
| [c/library_plan.c](../compiler/src/codegen/c/library_plan.c) | 43.c-namespace | — | 12 |
| [c/library_plan.h](../compiler/src/codegen/c/library_plan.h) | — | — | 0 |

### compiler/src/debug

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [debug_map_reader.c](../compiler/src/debug/debug_map_reader.c) | — | — | 0 |
| [debug_map_writer.c](../compiler/src/debug/debug_map_writer.c) | — | — | 0 |
| [debug_map.c](../compiler/src/debug/debug_map.c) | — | — | 0 |
| [debug_map.h](../compiler/src/debug/debug_map.h) | — | — | 0 |
| [scalar_facts.h](../compiler/src/debug/scalar_facts.h) | 43.debug-scalars | — | 0 |
| [source_stamp.h](../compiler/src/debug/source_stamp.h) | — | — | 0 |
| [task_layout.h](../compiler/src/debug/task_layout.h) | — | — | 0 |

### compiler/src

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [embedded_basic.h](../compiler/src/embedded_basic.h) | — | — | 0 |
| [standard_packages.h](../compiler/src/standard_packages.h) | — | — | 0 |

### driver/analysis

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [analysis_project.c](../driver/analysis/analysis_project.c) | — | — | 0 |
| [analysis_project.h](../driver/analysis/analysis_project.h) | — | — | 0 |
| [analysis_service.c](../driver/analysis/analysis_service.c) | — | — | 0 |
| [analysis_service.h](../driver/analysis/analysis_service.h) | — | — | 0 |
| [analysis_snapshot.c](../driver/analysis/analysis_snapshot.c) | — | — | 0 |
| [analysis_snapshot.h](../driver/analysis/analysis_snapshot.h) | — | — | 0 |

### driver/lsp

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [lsp_analysis.c](../driver/lsp/lsp_analysis.c) | — | — | 0 |
| [lsp_analysis.h](../driver/lsp/lsp_analysis.h) | — | — | 0 |
| [lsp_command.c](../driver/lsp/lsp_command.c) | — | — | 0 |
| [lsp_command.h](../driver/lsp/lsp_command.h) | — | — | 0 |
| [lsp_cursor.c](../driver/lsp/lsp_cursor.c) | — | — | 0 |
| [lsp_cursor.h](../driver/lsp/lsp_cursor.h) | — | — | 0 |
| [lsp_documents.c](../driver/lsp/lsp_documents.c) | — | — | 0 |
| [lsp_documents.h](../driver/lsp/lsp_documents.h) | — | — | 0 |
| [lsp_presentation.c](../driver/lsp/lsp_presentation.c) | — | — | 0 |
| [lsp_presentation.h](../driver/lsp/lsp_presentation.h) | — | — | 0 |
| [lsp_protocol.c](../driver/lsp/lsp_protocol.c) | — | — | 0 |
| [lsp_protocol.h](../driver/lsp/lsp_protocol.h) | — | — | 0 |
| [lsp_rename.c](../driver/lsp/lsp_rename.c) | — | — | 0 |
| [lsp_rename.h](../driver/lsp/lsp_rename.h) | — | — | 0 |
| [lsp_server.c](../driver/lsp/lsp_server.c) | — | — | 0 |
| [lsp_server.h](../driver/lsp/lsp_server.h) | — | — | 0 |

### driver/debug

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [dap_forward.c](../driver/debug/dap_forward.c) | — | — | 0 |
| [dap_forward.h](../driver/debug/dap_forward.h) | — | — | 0 |
| [dap_message.c](../driver/debug/dap_message.c) | — | — | 0 |
| [dap_message.h](../driver/debug/dap_message.h) | — | — | 0 |
| [dap_server.c](../driver/debug/dap_server.c) | — | — | 0 |
| [dap_server.h](../driver/debug/dap_server.h) | — | — | 0 |
| [debug_evaluate.c](../driver/debug/debug_evaluate.c) | — | — | 0 |
| [debug_evaluate.h](../driver/debug/debug_evaluate.h) | — | — | 0 |
| [debug_view.c](../driver/debug/debug_view.c) | 43.native-debug-display | — | 0 |
| [debug_view.h](../driver/debug/debug_view.h) | — | — | 0 |
| [ownership_snapshot.h](../driver/debug/ownership_snapshot.h) | — | — | 0 |
| [task_snapshot.h](../driver/debug/task_snapshot.h) | — | — | 0 |

### editors/vscode/src

| File | Owner decision IDs | Consumer groups | fail sites |
| --- | --- | --- | ---: |
| [commands.js](../editors/vscode/src/commands.js) | — | — | 0 |
| [debug.js](../editors/vscode/src/debug.js) | — | — | 0 |
| [feedback.js](../editors/vscode/src/feedback.js) | — | — | 0 |
| [lldb.js](../editors/vscode/src/lldb.js) | — | — | 0 |
| [lsp/client.js](../editors/vscode/src/lsp/client.js) | — | — | 0 |
| [lsp/providers.js](../editors/vscode/src/lsp/providers.js) | — | — | 0 |
| [lsp/rpc.js](../editors/vscode/src/lsp/rpc.js) | — | — | 0 |
| [meow.js](../editors/vscode/src/meow.js) | — | — | 0 |
| [project.js](../editors/vscode/src/project.js) | — | — | 0 |
| [tests.js](../editors/vscode/src/tests.js) | — | — | 0 |
