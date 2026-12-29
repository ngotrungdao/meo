#include "core/compiler_internal.h"
#include "../../../../driver/common/source_build.h"
#include "emit_c_callable.h"
#include "emit_c_class.h"
#include "emit_c_debug.h"
#include "emit_c_dispatch.h"
#include "emit_c_functions.h"
#include "emit_c_lowering.h"
#include "emit_c_literals.h"
#include "emit_c_map.h"
#include "emit_c_names.h"
#include "emit_c_reply.h"
#include "emit_c_runtime.h"
#include "emit_c_statics.h"
#include "emit_c_statements.h"
#include "emit_c_struct.h"
#include "emit_c_types.h"
#include "emit_c_values.h"
#include "../../../../runtime/concurrency/task_runtime.h"
#include "../../../../runtime/concurrency/isolate_runtime.h"
#include "../../../../runtime/async/async_operation_runtime.h"
#include "../../../../runtime/concurrency/retained_callback_runtime.h"
#include "../../../../runtime/async/async_stream_runtime.h"
#include "../../../../runtime/async/async_library_runtime.h"
#include "../../../../runtime/async/readiness_runtime.h"
#include "../../../../runtime/concurrency/channel_runtime.h"
#include <string.h>

static const struct {
    const char *function_name;
    const char *bridge_name;
} ios_callbacks[] = {
    {"application_did_become_active", "meo_ios_application_did_become_active"},
    {"application_will_resign_active", "meo_ios_application_will_resign_active"},
    {"application_did_enter_background", "meo_ios_application_did_enter_background"},
    {"application_will_enter_foreground", "meo_ios_application_will_enter_foreground"},
    {"application_will_terminate", "meo_ios_application_will_terminate"}
};

static void emit_ios_application_callbacks(FILE *output) {
    fputs("\n#ifdef MEO_IOS_APP\n", output);
    for (size_t i = 0; i < sizeof(ios_callbacks) / sizeof(ios_callbacks[0]); ++i) {
        fprintf(output, "void %s(void) {\n", ios_callbacks[i].bridge_name);
        for (Function *function = meo_context->functions; function; function = function->next)
            if (!function->external && !function->owner && !function->struct_owner &&
                token_module(function->name) == meo_context->entry_module &&
                equal(function->name.text, ios_callbacks[i].function_name)) {
                fputs("#ifdef MEO_TASKS\n"
                      "    MeoIosCallback frame = {0}, *saved = meo_ios_host_callback;\n"
                      "    if (!meo_current) meo_ios_host_callback = &frame;\n"
                      "#endif\n", output);
                fprintf(output, "    %s();\n", emit_c_function_name(function));
                fputs("#ifdef MEO_TASKS\n"
                      "    meo_ios_host_callback = saved;\n"
                      "#endif\n", output);
            }
        fputs("}\n", output);
    }
    fputs("#endif\n", output);
}

#include "emit_c_library.h"


static void emit_scalar_replies(FILE *stream, Function *functions) {
    unsigned char emitted[CHAR4 + 1][CHAR4 + 1] = {{0}};
    fputs(meo_reply_runtime, stream);
    for (Function *fn = functions; fn; fn = fn->next) {
        if (!fn->reachable || !reply_provider(fn)) continue;
        Binding *reply = reply_parameter(fn);
        if (reply->reply_inputs) continue;
        Type input = reply->reply_input, output = reply->reply_output;
        if (emitted[input][output]) continue;
        emitted[input][output] = 1;
        fprintf(stream, "MEO_DEFINE_REPLY(%s, %s, %s, %s, %s, %s, %s)\n",
                emit_c_reply_suffix(reply), emit_c_type(input), emit_c_type(output),
                emit_c_reply_abi(input), emit_c_reply_abi(output),
                input == CHAR4 ? "meo_native_char4_result" : "MEO_REPLY_VALUE",
                output == CHAR4 ? "meo_native_char4_result" : "MEO_REPLY_VALUE");
    }
    fputs("#undef MEO_DEFINE_REPLY\n#undef MEO_REPLY_VALUE\n", stream);
}

static void emit_native_string_arrays(FILE *out, int vectors, int depth) {
    if (vectors)
        fputs("static void *meo_native_cstring_vector(MeoEmbeddedList *list) {\n"
              "    if (list->count >= SIZE_MAX / sizeof(const char *)) meo_string_failure();\n"
              "    size_t total = (list->count + 1) * sizeof(const char *);\n"
              "    for (size_t i = 0; i < list->count; ++i) {\n"
              "        MeoString s = *(MeoString *)meo_list_stored_at(list, i);\n"
              "        if (s.length >= SIZE_MAX - total) meo_string_failure();\n"
              "        if (s.length && memchr(s.bytes, 0, s.length)) {\n"
              "            fputs(\"MEO C string contains NUL\\n\", stderr); meo_cleanup_and_exit();\n"
              "        }\n"
              "        total += s.length + 1;\n"
              "    }\n"
              "    const char **items = malloc(total);\n"
              "    if (!items) meo_string_failure();\n"
              "    char *bytes = (char *)(items + list->count + 1);\n"
              "    for (size_t i = 0; i < list->count; ++i) {\n"
              "        MeoString s = *(MeoString *)meo_list_stored_at(list, i);\n"
              "        items[i] = bytes;\n"
              "        if (s.length) memcpy(bytes, s.bytes, s.length);\n"
              "        bytes[s.length] = 0; bytes += s.length + 1;\n"
              "    }\n"
              "    items[list->count] = NULL;\n"
              "    return items;\n"
              "}\n", out);
    for (int d = 1; d <= depth; ++d) {
        emit_pack_level(out, d == 1 ? value_list_type(TEXT) : LIST_EMBED,
                        emit_c_format("meo_native_utf8_%d", d),
                        emit_c_format("struct meo_utf8_view_%d", d),
                        d > 1 ? emit_c_format("meo_native_utf8_%d", d - 1) : NULL);
    }
}

/* References come from resolved operations, including implicit native
   releases and escaped function values. The compiler arena owns the graph. */
void emit_c_edge(Function *caller, Function *target) {
    if (caller->references && caller->references->target == target) return;
    EmitReference *ref = allocate(sizeof(*ref));
    *ref = (EmitReference){target, caller->references};
    caller->references = ref;
}

static void enqueue(EmitCContext *ctx, Function *fn) {
    if (fn->reachable) return;
    fn->reachable = 1;
    fn->pending = ctx->pending;
    ctx->pending = fn;
}

void emit_c_reference(EmitCContext *ctx, Function *target) {
    if (!target || target == ctx->current_function) return;
    if (!ctx->current_function || ctx->static_initializer)
        enqueue(ctx, target);
    else
        emit_c_edge(ctx->current_function, target);
}

static void record_dispatch(EmitCContext *ctx, Function *root) {
    EmitBody *body = allocate(sizeof(*body));
    *body = (EmitBody){.function = root, .begin = ftell(ctx->output), .next = ctx->bodies};
    ctx->bodies = body;
    emit_c_virtual_dispatch(ctx->output, root);
    body->end = ftell(ctx->output);
    if (body->begin < 0 || body->end < body->begin)
        fail("cannot measure virtual dispatch");
}

static const char *select_functions(EmitCContext *ctx, MeoSourceBuild *build) {
    int rooted = 0;
    for (Function *fn = meo_context->functions; fn; fn = fn->next) {
        if (fn->external) continue;
        if (emit_c_is_entry(fn) || library_export(fn)) {
            enqueue(ctx, fn);
            rooted = 1;
        }
        if (!fn->owner && !fn->struct_owner && token_module(fn->name) == meo_context->entry_module)
            for (size_t i = 0; i < sizeof(ios_callbacks) / sizeof(ios_callbacks[0]); i++)
                if (equal(fn->name.text, ios_callbacks[i].function_name)) enqueue(ctx, fn);
    }
    /* A C fragment without entry points can be called by its host. */
    if (!rooted) {
        for (EmitBody *b = ctx->bodies; b; b = b->next) enqueue(ctx, b->function);
        for (Function *fn = meo_context->functions; fn; fn = fn->next) enqueue(ctx, fn);
    }
    while (ctx->pending) {
        Function *fn = ctx->pending;
        ctx->pending = fn->pending;
        if (fn->virtual_root) enqueue(ctx, fn->virtual_root);
        for (EmitReference *ref = fn->references; ref; ref = ref->next)
            enqueue(ctx, ref->target);
        if (source_external(fn)) token_module(fn->name)->native_used = 1;
    }
    for (EmitBody *b = ctx->bodies; b; b = b->next)
        if (b->function->reachable) ctx->features |= b->features;
    for (Module *m = first_module(); m; m = m->next)
        if (m->ready_provider && m->raise_error->reachable) m->native_used = 1;
    const char *late_source = compiler_select_sources(build);
    /* Identical copies may share C code. Conflicting definitions must never
       silently select an implementation based on module traversal order. */
    for (Module *m = first_module(); m; m = m->next) {
        if (!m->ready_provider || !m->native_used) continue;
        if (!m->native_source || !*m->native_source) {
            locate(m->ready_origin);
            fail("native.readiness provider '%s' requires an inline native source", m->ready_provider);
        }
        for (Module *n = m->next; n; n = n->next) {
            if (!n->native_used || !n->ready_provider || !equal(m->ready_provider, n->ready_provider)) continue;
            if (!m->native_source || !n->native_source || !equal(m->native_source, n->native_source)) {
                locate(n->ready_origin);
                fail("conflicting native.readiness provider '%s'", m->ready_provider);
            }
            n->native_used = 0;
        }
    }
    return late_source;
}

static void copy_range(EmitCContext *ctx, FILE *bodies, FILE *output, long begin, long end) {
    if (begin == end) return;
    if (ctx->debug) {
        if (!emit_c_debug_copy_range(ctx, bodies, output, begin, end))
            fail("could not translate compiler debug locations");
        return;
    }
    if (begin > end || fseek(bodies, begin, SEEK_SET))
        fail("could not read temporary C output");
    char buffer[8192];
    while (begin < end) {
        size_t size = end - begin > (long)sizeof(buffer) ? sizeof(buffer) : (size_t)(end - begin);
        if (fread(buffer, 1, size, bodies) != size || fwrite(buffer, 1, size, output) != size)
            fail("could not copy generated C function bodies");
        begin += (long)size;
    }
}

static const void *provider(Token name) {
    Module *m = token_module(name);
    return m ? (m->standard_source ? m->standard_source : m->package) : NULL;
}

/* Keep explicit host ABI checks and imported C layouts. Only package-owned
   declarations can drop their corresponding package link inputs. */
static int needs_declaration(Function *fn) {
    return fn->external && !source_external(fn) &&
           (fn->reachable || fn->unit_import || !provider(fn->name));
}

static int needs_native_units(const void *owner) {
    for (Module *m = first_module(); m; m = m->next)
        if (m->native_used && (m->standard_source ? m->standard_source : m->package) == owner)
            return 1;
    return 0;
}

static int uses_native_symbol(void *owner, const char *name) {
    int declared = 0;
    /* Duplicate readiness providers share one implementation. Select the
       union of their live callbacks before comparing the source buffers. */
    for (Module *m = first_module(); m; m = m->next) {
        if (!m->ready_provider || (m->standard_source ? m->standard_source : m->package) != owner) continue;
        if (ready_declares(m, name)) declared = 1;
        for (Module *n = first_module(); n; n = n->next)
            if (n->native_used && n->ready_provider && equal(m->ready_provider, n->ready_provider) &&
                compiler_uses_helper(n->ready_uses, name)) return 1;
    }
    for (Function *fn = meo_context->functions; fn; fn = fn->next)
        if (fn->external && equal(native_symbol(fn), name) && provider(fn->name) == owner) {
            if (fn->reachable || fn->unit_import) return 1;
            declared = 1;
        }
    for (StructType *s = meo_context->structs; s; s = s->next) {
        if (!s->native_struct || provider(s->name) != owner) continue;
        const char *tag = native_tag(s);
        if (equal(tag ? tag : s->native_alias, name)) return 1;
    }
    return declared ? 0 : -1;
}

static int needs_native_paths(const void *owner) {
    for (Function *fn = meo_context->functions; fn; fn = fn->next)
        if (needs_declaration(fn) && provider(fn->name) == owner) return 1;
    for (StructType *s = meo_context->structs; s; s = s->next)
        if (s->native_struct && provider(s->name) == owner) return 1;
    return 0;
}

/* Compile each independently selected C unit with its own package's live
   source bindings and declared mixed imports. Never copy inline bodies, helpers, unrelated tags
   or the generated runtime into a user translation unit. Use the existing
   compiler-owned scratch stream after the last recorded function range,
   so an allocation failure cannot strand a driver stream or graph. */
static void collect_unit_contracts(MeoSourceBuild *build, FILE *scratch) {
    if (!build->has_provider) return;
    for (Module *m = first_module(); m; m = m->next) {
        const void *owner = m->standard_source ? m->standard_source : m->package;
        if (!owner) continue;
        int units = m->native_used && build->has_provider(build->provider_context, owner, 1);
        if (!units && !build->has_provider(build->provider_context, owner, 0)) continue;
        long begin = ftell(scratch);
        if (begin < 0) fail("cannot record C unit declarations");
        MeoNativeImport *imports = NULL;
        int requires_headers = 0;
        for (Function *f = meo_context->functions; f; f = f->next) {
            if (!f->external || token_module(f->name) != m) continue;
            /* Only the selected unit can tell us which of the remaining
               mixed imports it uses. Keep these out of Meo reachability. */
            if (!f->reachable && !(units && f->linked_external)) continue;
            const SourceFile *file = f->name.range.file;
            size_t column = file && f->name.line > 0 && (size_t)f->name.line <= file->line_count ?
                            f->name.range.begin - file->lines[f->name.line - 1] + 1 : 1;
            MeoNativeImport *entry = allocate(sizeof *entry);
            *entry = (MeoNativeImport){file ? file->path : f->name.path, native_symbol(f),
                                       f->name.line, !source_external(f), column, imports,
                                       f->reachable ? NULL : &f->unit_import};
            imports = entry;
            if (!units) continue;
            StructType *result = struct_for_type(f->external_result);
            if (result) {
                const char *tag = native_tag(result);
                if (tag) fprintf(scratch, "struct %s;\n", tag);
                else requires_headers = 1;
            }
            if (string_sink_result(f)) fputs("struct meo_string_sink;\n", scratch);
            for (Binding *p = f->parameters; p; p = p->next) {
                StructType *type = struct_for_type(p->type);
                if (type) {
                    const char *tag = native_tag(type);
                    if (tag) fprintf(scratch, "struct %s;\n", tag);
                    else requires_headers = 1;
                }
                if (p->reply_inputs) {
                    if (struct_for_type(p->reply_output) || (value_list(p->reply_result->list_type) &&
                        struct_for_type(list_element_type(p->reply_result->list_type)))) requires_headers = 1;
                    for (Binding *slot = p->reply_inputs; slot; slot = slot->next)
                        if (struct_for_type(slot->type) || (value_list(slot->list_type) &&
                            struct_for_type(list_element_type(slot->list_type)) &&
                            struct_for_type(list_element_type(slot->list_type))->native_struct)) requires_headers = 1;
                    fputs("struct meo_utf8_view;\n", scratch);
                }
                if (p->type == TEXT) fputs("struct meo_utf8_view;\n", scratch);
                if (p->native_string_depth > 0)
                    fprintf(scratch, "struct meo_utf8_view_%d;\n", p->native_string_depth);
            }
            emit_c_validation_declaration(scratch, f);
        }
        long end = ftell(scratch);
        if (end < begin || fflush(scratch) || ferror(scratch) || fseek(scratch, begin, SEEK_SET))
            fail("cannot finish C unit declarations");
        size_t size = (size_t)(end - begin);
        char *text = allocate(size + 1);
        if (fread(text, 1, size, scratch) != size || fseek(scratch, end, SEEK_SET))
            fail("cannot read C unit declarations");
        text[size] = 0;
        MeoNativeContract *contract = allocate(sizeof *contract);
        *contract = (MeoNativeContract){owner, units ? text : NULL, imports, build->contracts, requires_headers};
        build->contracts = contract;
    }
}

/* Tagged types can be forward declared. A typedef name only becomes
   available in the second validation pass, after the selected headers. */
static int signature_uses_typedef(Function *fn) {
    StructType *record = struct_for_type(fn->external_result);
    if (record && !native_tag(record)) return 1;
    for (Binding *p = fn->parameters; p; p = p->next) {
        record = struct_for_type(p->type);
        if (record && !native_tag(record)) return 1;
        if (p->type == C_REPLY && p->reply_inputs) {
            if (struct_for_type(p->reply_output) || (value_list(p->reply_result->list_type) &&
                struct_for_type(list_element_type(p->reply_result->list_type)))) return 1;
            for (Binding *s = p->reply_inputs; s; s = s->next)
                if (struct_for_type(s->type) || (value_list(s->list_type) &&
                    struct_for_type(list_element_type(s->list_type)) &&
                    struct_for_type(list_element_type(s->list_type))->native_struct)) return 1;
        }
    }
    return 0;
}

/* Each generated validation is a separate C line. Reset its origin even
   for consecutive checks of the same field. */
static void validation_origin(FILE *out, Token token) {
    if (!token.path) return;
    fprintf(out, "#line %d ", token.line);
    emit_c_directive_path(out, token.path);
    fputc('\n', out);
}

void emit_program(MeoSourceBuild *build) {
    EmitCContext context = {0};
    EmitCContext *ctx = &context;
    emit_c_debug_program_begin(ctx, build->debug_map, build->generated_source_path);
    ctx->source_debug_locals = build->source_debug_locals;
    ctx->debug_tasks = build->debug_tasks;
    /* Lowering discovers closure classes and callback adapters
       needed by the declaration section. */
    FILE *bodies;
    long body_size = 0;
    flow_invalidate_receiver();
    bodies = open_function_output();
    ctx->output = bodies;
    emit_c_lower_program_functions(ctx);
    body_size = ftell(bodies);
    EmitBody *functions_start = ctx->bodies;
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next)
        for (Function *method = class_type->methods; method; method = method->next)
            if (method->virtual_root == method && !method->generic_template)
                record_dispatch(ctx, method);
    for (Function *function = meo_context->functions; function; function = function->next)
        if (function->generic_origin && function->virtual_root == function)
            record_dispatch(ctx, function);
    /* All virtual targets are known before resource flow and reachability. */
    for (EmitBody *b = functions_start; b; b = b->next)
        if (b->resource_body) check_resource_flow(b->function, b->resource_body, sema_resource_targets);
    build->uses_symbol = uses_native_symbol;
    const char *late_source = select_functions(ctx, build);
    build->needs_native = needs_native_paths;
    build->needs_units = needs_native_units;
    collect_unit_contracts(build, bodies);
    if (build->prepare && !build->prepare(build, build->prepare_context))
        fail("cannot prepare native build inputs");
    if (build->prepared_source) {
        for (Module *m = first_module(); m; m = m->next) {
            if (!m->native_used || !m->native_source) continue;
            const void *owner = m->standard_source ? m->standard_source : m->package;
            const char *source = build->prepared_source(build->provider_context, owner);
            if (source) m->native_source = source;
        }
    }
    emit_c_debug_set_generated_path(ctx, build->generated_source_path);
    FILE *destination = build->generated, *external_declarations = build->declarations;
    FILE *external_symbols = build->symbols, *library_header = build->library_header;
    int string_depth = 0, string_vectors = 0;
    for (Function *function = meo_context->functions; function; function = function->next)
        if (function->external && (function->reachable || needs_declaration(function)))
            for (Binding *p = function->parameters; p; p = p->next) {
                if (p->native_string_depth > string_depth)
                    string_depth = p->native_string_depth;
                if (p->native_string_depth < 0)
                    string_vectors = 1;
            }
    int has_native_structs = string_depth != 0 || build->source_headers;
    if (has_native_structs && external_declarations) {
        fputs("#define MEO_NEEDS_NATIVE_STRUCT_HEADERS 1\n", external_declarations);
        for (int d = 1; d <= string_depth; ++d)
            fprintf(external_declarations, "struct meo_utf8_view_%d;\n", d);
    }
    for (StructType *structure = meo_context->structs; structure; structure = structure->next)
        if (structure->native_struct) {
            if (!external_declarations)
                fail("C structs require native header validation");
            if (!has_native_structs)
                fputs("#define MEO_NEEDS_NATIVE_STRUCT_HEADERS 1\n", external_declarations);
            has_native_structs = 1;
            const char *tag = native_tag(structure);
            if (tag) fprintf(external_declarations, "struct %s;\n", tag);
            if (structure->native_alias)
                fprintf(external_declarations,
                        "#if defined(MEO_NATIVE_STRUCT_CHECKS) && defined(%s)\n"
                        "#error C record alias must not be a macro\n#endif\n",
                        tag ? tag : structure->native_alias);
        }
    for (Function *function = meo_context->functions; function; function = function->next) {
        if (!needs_declaration(function)) continue;
        if (!external_declarations) {
            locate(function->name);
            fail("external functions are not available until C header and library validation is implemented");
        }
        {
            ctx->output = external_declarations;
            if (string_sink_result(function))
                fputs("struct meo_string_sink;\n", ctx->output);
            for (Binding *p = function->parameters; p; p = p->next)
                if (p->type == TEXT || p->reply_inputs) {
                    fputs("struct meo_utf8_view;\n", ctx->output);
                    break;
                }
            int after_headers = has_native_structs && signature_uses_typedef(function);
            if (after_headers) fputs("#ifdef MEO_NATIVE_STRUCT_CHECKS\n", ctx->output);
            if (after_headers && reply_provider(function)) {
                Binding *reply = function->parameters;
                while (reply->type != C_REPLY) reply = reply->next;
                validation_origin(ctx->output, reply->declaration);
                fputs("_Static_assert(0", ctx->output);
                for (Binding *s = reply->reply_inputs; s; s = s->next)
                    if (struct_for_type(s->type))
                        fprintf(ctx->output, " + sizeof(%s)", emit_c_reply_abi(s->type));
                if (struct_for_type(reply->reply_output))
                    fprintf(ctx->output, " + sizeof(%s)", emit_c_reply_abi(reply->reply_output));
                fputs(" <= 20480, \"c_reply record payload exceeds 20480 bytes\");\n", ctx->output);
                validation_origin(ctx->output, function->name);
            }
            emit_c_validation_declaration(ctx->output, function);
            if (emit_c_has_library_inout(function)) {
                emit_c_inout_signature(ctx->output, function);
                fputs(";\n", ctx->output);
            }
            if (after_headers) fputs("#endif\n", ctx->output);
            unsigned arity = parameter_count(function) + string_sink_result(function) + reply_provider(function);
            for (Binding *p = function->parameters; p; p = p->next)
                if (p->type == WEAK && p->list_type) ++arity; /* IDs and count */
            fprintf(external_symbols, "%s %u %d\n", native_symbol(function), arity,
                    function->unit_import || (function->reachable && function->external_called));
        }
    }
    if (external_declarations)
        emit_native_transfer_literal_checks(external_declarations, 1);
    if (has_native_structs) {
        fputs("#ifdef MEO_NATIVE_STRUCT_CHECKS\n", external_declarations);
        for (int d = 1; d <= string_depth; ++d) {
            const char *tag = emit_c_format("meo_utf8_view_%d", d);
            const char *element = d == 1 ? "unsigned char" : emit_c_format("struct meo_utf8_view_%d", d - 1);
            fprintf(external_declarations,
                    "struct __meo_shadow_%s { const %s *data; size_t length; };\n"
                    "typedef char __meo_check_%s[(sizeof(struct %s) == sizeof(struct __meo_shadow_%s) &&\n"
                    "    _Alignof(struct %s) == _Alignof(struct __meo_shadow_%s) &&\n"
                    "    offsetof(struct %s, data) == 0 &&\n"
                    "    offsetof(struct %s, length) == offsetof(struct __meo_shadow_%s, length) &&\n"
                    "    __builtin_types_compatible_p(__typeof__(&((struct %s *)0)->data), const %s **) &&\n"
                    "    __builtin_types_compatible_p(__typeof__(&((struct %s *)0)->length), size_t *)) ? 1 : -1];\n",
                    tag, element, tag, tag, tag, tag, tag, tag, tag, tag, tag, element, tag);
        }
        for (StructType *structure = meo_context->structs; structure; structure = structure->next) {
            if (!structure->native_struct) continue;
            /* Clang knows when two different typedef spellings (or a tag and
               a typedef) refer to one record. Never invent two identities. */
            for (StructType *other = meo_context->structs; other != structure; other = other->next) {
                if (!other->native_struct || (native_tag(other) && native_tag(structure))) continue;
                validation_origin(external_declarations, structure->name);
                fprintf(external_declarations,
                        "_Static_assert(!__builtin_types_compatible_p(%s, %s), "
                        "\"duplicate C record identity for %s and %s\");\n",
                        emit_c_native_record(other), emit_c_native_record(structure),
                        other->name.text, structure->name.text);
            }
            if (structure->native_opaque) {
                if (structure->name.path) fputs("#line 1 \"<Meo native validation>\"\n", external_declarations);
                continue;
            }
            const char *tag = structure->native_alias ?
                              emit_c_symbol("alias_", structure->name) : structure->name.text;
            const char *prefix = structure->native_alias ? "" : "struct ";
            const char *record = structure->native_alias ? structure->native_alias : structure->name.text;
            validation_origin(external_declarations, structure->name);
            fprintf(external_declarations, "struct __meo_shadow_%s {\n", tag);
            for (Binding *field = structure->fields; field; field = field->next) {
                validation_origin(external_declarations, field->declaration);
                fprintf(external_declarations, "    %s %s", native_struct_field_type(field),
                        field->native_field_name);
                if (field->native_field_count)
                    fprintf(external_declarations, "[%zu]", field->native_field_count);
                fputs(";\n", external_declarations);
            }
            fputs("};\n", external_declarations);
            /* A single-member union can have the same layout as a struct. */
            if (!native_tag(structure)) {
                validation_origin(external_declarations, structure->name);
                fprintf(external_declarations,
                        "_Static_assert(__builtin_classify_type(*(%s *)0) == "
                        "__builtin_classify_type(*(struct __meo_shadow_%s *)0), "
                        "\"expected C struct %s\");\n", record, tag, record);
            }
            if (structure->reply_checked)
                fprintf(external_declarations,
                        "_Static_assert(sizeof(%s%s) <= 8192, \"c_reply record exceeds 8192 bytes\");\n",
                        prefix, record);
            /* Report a bad member before any consequent size/alignment change. */
            for (Binding *field = structure->fields; field; field = field->next) {
                const char *name = field->native_field_name;
                validation_origin(external_declarations, field->declaration);
                /* Compare pointers to the entire field, including array extent and
                   qualifiers. sizeof also rejects a compatible incomplete tail. */
                fprintf(external_declarations,
                        "_Static_assert(__builtin_types_compatible_p(__typeof__(&((%s%s *)0)->%s), "
                        "__typeof__(&((struct __meo_shadow_%s *)0)->%s)), "
                        "\"C field type mismatch: %s.%s\");\n",
                        prefix, record, name, tag, name, record, name);
                if (field->native_field_count) {
                    validation_origin(external_declarations, field->declaration);
                    fprintf(external_declarations,
                            "_Static_assert(sizeof(((%s%s *)0)->%s) == "
                            "sizeof(((struct __meo_shadow_%s *)0)->%s), "
                            "\"C array extent mismatch: %s.%s\");\n",
                            prefix, record, name, tag, name, record, name);
                }
                validation_origin(external_declarations, field->declaration);
                fprintf(external_declarations,
                        "_Static_assert(offsetof(%s%s, %s) == offsetof(struct __meo_shadow_%s, %s), "
                        "\"C field offset mismatch: %s.%s\");\n",
                        prefix, record, name, tag, name, record, name);
            }
            validation_origin(external_declarations, structure->name);
            fprintf(external_declarations,
                    "_Static_assert(sizeof(%s%s) == sizeof(struct __meo_shadow_%s), "
                    "\"C record size mismatch: %s\");\n", prefix, record, tag, record);
            validation_origin(external_declarations, structure->name);
            fprintf(external_declarations,
                    "_Static_assert(_Alignof(%s%s) == _Alignof(struct __meo_shadow_%s), "
                    "\"C record alignment mismatch: %s\");\n", prefix, record, tag, record);
            if (structure->name.path) fputs("#line 1 \"<Meo native validation>\"\n", external_declarations);
        }
        fputs("#endif\n", external_declarations);
    }
    if (external_declarations && (fflush(external_declarations) || ferror(external_declarations) ||
                                  fflush(external_symbols) || ferror(external_symbols)))
        fail("could not write external declarations");
    if (body_size < 0 || fflush(bodies) || ferror(bodies))
        fail("could not write temporary C output");
    ctx->output = destination;
    int tasks = 0, isolates = 0, channels = 0;
    for (Class *type = meo_context->classes; type; type = type->next) {
        if (type->task_result) tasks = 1;
        if (type->isolate) isolates = 1;
        if (type->channel_message) channels = 1;
    }
    for (StructType *type = meo_context->structs; type; type = type->next)
        if (type->endpoint_message) channels = 1;
    if (channels) {
        tasks = isolates = 1;
        fputs("#define MEO_CHANNELS 1\n", destination);
    }
    int stream = ctx->features & USE_STREAM;
    int async_ops = (ctx->features & USE_LIBRARY) || stream || (ctx->features & USE_READINESS) || (ctx->features & USE_CALLBACKS) || (tasks && (ctx->features & USE_TIMER));
    if (async_ops) {
        tasks = isolates = 1;
        fputs("#define MEO_ASYNC_OPERATIONS 1\n", destination);
        if ((ctx->features & USE_CALLBACKS))
            fputs("#define MEO_RETAINED_CALLBACKS 1\n", destination);
        if ((ctx->features & USE_LIBRARY))
            fputs("#define MEO_ASYNC_LIBRARY 1\n", destination);
        if (stream)
            fputs("#define MEO_ASYNC_STREAM 1\n", destination);
        if (ctx->features & USE_READINESS)
            fputs("#define MEO_READINESS 1\n#if defined(_WIN32) && !defined(WIN32_LEAN_AND_MEAN)\n#define WIN32_LEAN_AND_MEAN 1\n"
                  "#elif defined(__linux__) && !defined(_GNU_SOURCE)\n#define _GNU_SOURCE 1\n#endif\n", destination);
    }
    if (isolates)
        fputs("#define MEO_ISOLATES 1\n", destination);
    fputs("#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)\n#define _DARWIN_C_SOURCE 1\n#endif\n", destination);
    if (tasks) {
        if (ctx->debug_tasks)
            fputs("#define MEO_DEBUG_TASKS 1\n", destination);
        if (library_header)
            fail("tasks require an executable scheduler");
        fputs("#define MEO_TASKS 1\n#define MEO_INTERNAL_COROUTINE_STATE 1\n"
              "#ifndef _DEFAULT_SOURCE\n#define _DEFAULT_SOURCE 1\n#endif\n", destination);
    }
    fputs("#ifdef MEO_IOS_APP\n#define main meo_program_main\n#endif\n", ctx->output);
    if (isolates)
        fputs(meo_isolate_heap, destination);
    if (ctx->features & USE_READINESS) fputs(meo_readiness_api, ctx->output);
    emit_c_runtime_prefix(ctx->output, late_source, ctx->features, build->source_headers);
    emit_native_transfer_literal_checks(ctx->output, 0);
    fputs("#ifdef MEO_LIBRARY_RUNTIME\n#define MEO_INTERNAL static\n"
          "#else\n#define MEO_INTERNAL\n#endif\n", ctx->output);
    for (StructType *structure = meo_context->struct_layouts; structure; structure = structure->layout_next)
        if (structure->enum_type)
            emit_c_enum_type(ctx->output, structure);
    for (Type type = NULL_INTEGER; type <= NULL_TEXT; type++) {
        Type base = base_value_type(type);
        const char *base_c = emit_c_type(base);
        const char *nullable_c = emit_c_type(type);
        fprintf(ctx->output, "typedef struct { uint8_t present; %s value; } %s;\n",
                base_c, nullable_c);
    }
    fprintf(ctx->output, "typedef struct { uint8_t present; uint32_t value; } %s;\n\n",
            emit_c_type(NULL_CHAR4));
    fputc('\n', ctx->output);
    emit_c_runtime_after_types(ctx->output, ctx->features);
    if (tasks)
        fputs(meo_task_runtime, ctx->output);
    if (ctx->features & USE_REPLY)
        emit_scalar_replies(ctx->output, meo_context->functions);
    else
        fputs("#define meo_reply_field(obj, slot, size, write) (slot)\n", ctx->output);
    if (channels)
        fputs(meo_channel_types, ctx->output);
    if (has_native_structs && !build->source_headers)
        fputs("/* MEO_NATIVE_HEADER_INCLUDES */\n#ifndef MEO_NATIVE_HEADERS_INCLUDED\n"
              "#error C struct headers must be supplied by the Meo driver\n#endif\n", ctx->output);
    /* An inline fragment can introduce macros after the separate header
       validation pass. Check the spelling again in the actual caller. */
    for (StructType *s = meo_context->structs; s; s = s->next)
        if (s->native_alias) {
            const char *name = native_tag(s);
            if (!name) name = s->native_alias;
            fprintf(ctx->output, "#ifdef %s\n#error C record alias must not be a macro: %s\n#endif\n", name, name);
        }
    for (Function *fn = meo_context->functions; fn; fn = fn->next)
        if (fn->reachable && fn->native_alias)
            fprintf(ctx->output, "#ifdef %s\n#error C function alias must not be a macro: %s\n#endif\n",
                    fn->native_alias, fn->native_alias);
    emit_native_string_arrays(ctx->output, string_vectors, string_depth);
    for (StructType *structure = meo_context->struct_layouts; structure; structure = structure->layout_next) {
        emit_c_struct(ctx->output, structure);
        if (structure->exception_type)
            emit_c_exception_type(ctx->output, structure);
    }
    /* Managed results need their generated layout before the package bridge. */
    for (MapType *type = meo_context->map_types; type; type = type->next)
        emit_c_map_type(ctx->output, &ctx->temporary_id, type);
    if (ctx->features & USE_REPLY)
        emit_c_ordered_replies(ctx->output, meo_context->struct_layouts, meo_context->functions);
    emit_c_struct_collection_copies(ctx->output);
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next)
        emit_c_class(ctx->output, class_type);
    emit_c_class_copies(ctx->output);
    emit_c_interface_casts(ctx->output, ctx->interface_casts);
    emit_c_static_declarations(ctx);
    if (isolates) {
        fputs(meo_isolate_runtime, ctx->output);
        fputs(meo_async_operation_runtime, ctx->output);
        /* Native probes can enable callbacks independently of Meo declarations. */
        fputs(meo_retained_callback_runtime, ctx->output);
        if (ctx->features & USE_READINESS) {
            fputs("static const MeoReadyProvider *const meo_providers[] = {\n", ctx->output);
            for (Module *m = first_module(); m; m = m->next)
                if (m->native_used && m->ready_provider)
                    fprintf(ctx->output, "    &%s,\n", m->ready_provider);
            fputs("    NULL\n};\n", ctx->output);
            fputs(meo_readiness_runtime, ctx->output);
        }
        if (stream)
            fputs(meo_async_stream_runtime, ctx->output);
        if ((ctx->features & USE_LIBRARY))
            fputs(meo_async_library_runtime, ctx->output);
        fputs(meo_isolate_scheduler, ctx->output);
    }
    if (channels)
        fputs(meo_channel_runtime, ctx->output);
    if (tasks && ctx->debug_tasks)
        fputs(meo_debug_task_runtime, ctx->output);
    fputs(tasks ? "#define MEO_ENTRY meo_task_main\n" : "#define MEO_ENTRY main\n", ctx->output);
    for (Function *function = meo_context->functions; function; function = function->next) {
        if (!function->reachable || function->abstract_method)
            continue;
        if (emit_c_has_call_site(function)) {
            emit_c_site_signature(ctx->output, function);
            fputs(";\n", ctx->output);
        }
        emit_c_signature(ctx->output, function);
        fputs(";\n", ctx->output);
    }
    for (Function *function = meo_context->functions; function; function = function->next) {
        if (!function->reachable) continue;
        if (function->native_async_thunk) {
            fprintf(ctx->output, "static int64_t meo_async_thunk_%d(MeoLibraryJob *job, uint8_t *data) "
                    "{ return %s(data, job->length", function->native_async_thunk, emit_c_function_name(function));
            unsigned i = 0;
            for (Binding *p = function->parameters->next->next; p; p = p->next) {
                if (p->native_pointer == 2) {
                    fputs(", data + job->length, job->error_size", ctx->output);
                    p = p->next;
                } else if (p->type == NATIVE_PTR && !p->native_pointer) {
                    fputs(", &job->poll", ctx->output);
                } else {
                    fprintf(ctx->output, ", job->leases[%u].handle", i++);
                }
            }
            fputs("); }\n", ctx->output);
        }
        if (!function->native_release_thunk)
            continue;
        Binding *parameter = function->parameters;
        if (parameter->native_release_nonzero)
            fputs("#if INT_MAX > INT64_MAX || INT_MIN < INT64_MIN\n"
                  "#error C int must fit in int64_t for native release status\n"
                  "#endif\n", ctx->output);
        StructType *structure = struct_for_type(parameter->type);
        const char *type = structure ? emit_c_native_record(structure) :
                           parameter->type == BOOL ? "_Bool" : emit_c_type(parameter->type);
        if (parameter->native_release_nonzero && !parameter->native_pointer)
            fprintf(ctx->output, "static int64_t meo_native_release_thunk_%d(void *handle) { return (int64_t)%s(handle); }\n",
                    function->native_release_thunk, emit_c_function_name(function));
        else
            fprintf(ctx->output, "static %s meo_native_release_thunk_%d(void *handle) { %s%s((%s%s *)handle); }\n",
                    parameter->native_release_nonzero ? "int64_t" : "void",
                    function->native_release_thunk, parameter->native_release_nonzero ? "return (int64_t)" : "",
                    emit_c_function_name(function), parameter->native_pointer == 1 ? "const " : "", type);
    }
    for (StructType *structure = meo_context->structs; structure; structure = structure->next) {
        if (structure->constructor && structure->constructor->reachable) {
            emit_c_signature(ctx->output, structure->constructor);
            fputs(";\n", ctx->output);
        }
        for (Function *method = structure->methods; method; method = method->next) {
            if (!method->reachable || method->generic_template)
                continue;
            emit_c_signature(ctx->output, method);
            fputs(";\n", ctx->output);
        }
    }
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next) {
        for (Function *ctor = class_type->constructor; ctor; ctor = ctor->next_constructor) {
            if (!ctor->reachable) continue;
            emit_c_signature(ctx->output, ctor);
            fputs(";\n", ctx->output);
        }
        for (Function *method = class_type->methods; method; method = method->next) {
            if (!method->reachable || method->abstract_method || method->generic_template)
                continue;
            emit_c_signature(ctx->output, method);
            fputs(";\n", ctx->output);
            if (method->task_body) {
                const char *name = emit_c_function_name(method);
                fprintf(ctx->output, "static void %s_task(MeoObject *env, void *out) {\n    ", name);
                if (method->type != VOID)
                    fprintf(ctx->output, "*(%s *)out = ", emit_c_type(method->type));
                fprintf(ctx->output, "%s(env);\n}\n", name);
            }
        }
    }
    fputc('\n', ctx->output);
    emit_c_debug_prepare_copy(ctx, destination);
    for (EmitBody *b = ctx->bodies; b != functions_start; b = b->next)
        if (b->function->reachable) copy_range(ctx, bodies, destination, b->begin, b->end);
    /* Bound method wrappers can call virtual dispatchers. */
    emit_c_callable_wrappers(ctx->output, ctx->callable_wrappers);
    long start = 0;
    for (EmitBody *b = functions_start; b; b = b->next)
        if (!b->function->reachable) {
            copy_range(ctx, bodies, destination, start, b->begin);
            start = b->end;
        }
    copy_range(ctx, bodies, destination, start, body_size);
    if (tasks) {
        fputs("static void meo_main_body(MeoObject *env, void *out) { *(int *)out = meo_task_main(); }\n", destination);
        fputs("#ifdef MEO_PROCESS_ARGV\n"
                  "int main(int argc, char **argv) {\n"
                  "    meo_process_init(argc, argv);\n"
                  "#else\nint main(void) {\n#endif\n", destination);
        fputs("    return meo_task_schedule(meo_main_body);\n}\n", destination);
    }
    /* Preserve main as the debugger-visible entry and scheduler wrapper.
       Only the Windows executable driver selects the Unicode CRT startup. */
    fputs("#if defined(_WIN32) && defined(MEO_WINDOWS_WMAIN) && !defined(MEO_LIBRARY_RUNTIME)\n"
          "/* Preserve literal '*' and '?' instead of expanding filenames in MinGW startup. */\n"
          "int _dowildcard = 0;\n"
          "int wmain(int argc, wchar_t **argv) {\n"
          "#ifdef MEO_PROCESS_WIDE_START\n"
          "    MEO_PROCESS_WIDE_START(argc, argv);\n"
          "#endif\n"
          "    return main();\n}\n#endif\n", destination);
    emit_ios_application_callbacks(ctx->output);
    emit_c_library_exports(ctx->output, library_header);
    if (isolates)
        fputs("#pragma pop_macro(\"free\")\n#pragma pop_macro(\"calloc\")\n#pragma pop_macro(\"malloc\")\n#pragma pop_macro(\"realloc\")\n", destination);

    if (fflush(ctx->output) || ferror(ctx->output))
        fail("could not write generated C");
    emit_c_debug_program_finish(ctx, build->debug_map);
}
