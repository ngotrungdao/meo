#include "emit_c_reply.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"

/* Record values are native typedefs. Rebuild only declared members in a
   zero-initialized destination, validating Unicode at every nesting level. */
static const char *reply_copy(Type type, const char *value) {
    if (type == CHAR4) return emit_c_format("meo_native_char4_result(%s)", value);
    if (struct_for_type(type)) return emit_c_format("meo_reply_record_%u(%s)", (unsigned)type, value);
    return value;
}

static void emit_reply_record(FILE *out, StructType *record) {
    const char *type = emit_c_type(record->type);
    fprintf(out, "static %s meo_reply_record_%u(%s src) {\n"
                 "    _Static_assert(sizeof(%s) <= 8192, \"c_reply record exceeds 8192 bytes\");\n"
                 "    %s dst = {0};\n", type, (unsigned)record->type, type, type, type);
    for (Binding *f = record->fields; f; f = f->next) {
        const char *name = f->native_field_name;
        if (f->native_field_count)
            fprintf(out, "    memcpy(dst.%s, src.%s, sizeof(dst.%s));\n", name, name, name);
        else
            fprintf(out, "    dst.%s = %s;\n", name, reply_copy(f->type, emit_c_format("src.%s", name)));
    }
    fputs("    return dst;\n}\n", out);
}

static void reply_handler_type(FILE *out, Binding *reply) {
    int sink = reply->reply_result->list_type;
    fprintf(out, "%s (*handler)(", emit_c_type(sink ? BOOL : reply->reply_output));
    for (Binding *p = reply->reply_inputs; p; p = p->next)
        fprintf(out, "%s%s", p->runtime_type == RT_NATIVE_VIEW ? "const MeoReplyBytes *" : emit_c_type(p->type), p->next ? ", " : "");
    if (sink) fputs(", MeoWeakControl *", out);
    fputc(')', out);
}

static void reply_environment_type(FILE *out, Binding *reply, const char *separator) {
    fprintf(out, "%s%s (*invoke)(MeoWeakControl *", separator, emit_c_type(reply->reply_result->list_type ? BOOL : reply->reply_output));
    for (Binding *p = reply->reply_inputs; p; p = p->next)
        fprintf(out, ", %s", p->runtime_type == RT_NATIVE_VIEW ? "const MeoReplyBytes *" : emit_c_type(p->type));
    if (reply->reply_result->list_type) fputs(", MeoWeakControl *", out);
    fprintf(out, ")%sMeoWeakControl *environment", separator);
}

/* Each weak registration borrows one already tracked control for this
   invocation. Index and class are fixed by the checked signature. The
   monotonic serial is shared with tickets so neither can alias the other. */
static StructType *text_row(Binding *slot) {
    if (!value_list(slot->list_type)) return NULL;
    StructType *row = struct_for_type(list_element_type(slot->list_type));
    return row && row->reply_text_fields ? row : NULL;
}

static void reply_check_input(FILE *out, Function *fn, Binding *p, unsigned i) {
    if (p->type == TEXT) {
        fprintf(out, "    if (!meo_reply_text_input(in->a%u, in->n%u, &budget)) goto reject;\n", i, i);
    } else if (p->list_type) {
        MapType *map = map_type(p->list_type);
        const char *element = emit_c_reply_array(p);
        fprintf(out, "    if (!meo_reply_elements(in->a%u, in->n%u, sizeof(%s), _Alignof(%s), limit, payload)) goto reject;\n",
                i, i, element, element);
        if (nested_list(p->list_type))
            fprintf(out, "    if (!meo_reply_rows(in->b%u, in->m%u, in->n%u, limit, payload)) goto reject;\n", i, i, i);
        if (map && map->value != VOID) {
            const char *value = emit_c_reply_abi(map->value);
            fprintf(out, "    if (in->n%u != in->m%u || !meo_reply_elements(in->b%u, in->m%u, sizeof(%s), _Alignof(%s), limit, payload)) goto reject;\n",
                    i, i, i, i, value, value);
        }
        StructType *row = text_row(p);
        if (row) {
            unsigned width = row->reply_text_fields;
            const char *type = emit_c_type(row->type);
            fprintf(out, "    if (in->n%u %% %u || in->n%u / %u > *payload / sizeof(%s)) goto reject;\n"
                         "    *payload -= (size_t)(in->n%u / %u) * sizeof(%s);\n",
                    i, width, i, width, type, i, width, type);
        }
        if (row || (value_list(p->list_type) && list_element_type(p->list_type) == TEXT))
            fprintf(out, "    for (size_t k = 0; k < in->n%u; ++k)\n"
                         "        if (!meo_reply_text_input((const uint8_t *)in->a%u[k].bytes, in->a%u[k].length, &budget)) goto reject;\n",
                    i, i, i);
    } else if (p->type == WEAK) {
        fprintf(out, "    MeoWeakControl *v%u;\n", i);
        unsigned j = 0;
        for (Binding *q = fn->parameters; q->type != C_REPLY; q = q->next, ++j)
            if (q->type == WEAK && !q->list_type && q->class_type == p->class_type)
                fprintf(out, "    if (in->a%u == s->id%u) v%u = s->weak%u;\n    else ", i, j, i, j);
        fputs("goto reject;\n", out);
    }
}

static void reply_unpack(FILE *out, Function *fn, Binding *p, unsigned i) {
    if (p->runtime_type == RT_NATIVE_VIEW) {
        fputs("    const MeoReplyBytes view = {in->a0, in->n0, call->ticket};\n"
              "    const MeoReplyBytes *v0 = &view;\n", out);
    } else if (p->type == TEXT) {
        fprintf(out, "    MeoString v%u = meo_string_materialize(meo_string_view((const char *)in->a%u, in->n%u));\n"
                     "    MeoOwner t%u; meo_track_text(&t%u, &v%u);\n", i, i, i, i, i, i);
    } else if (p->list_type) {
        MapType *map = map_type(p->list_type);
        fprintf(out, "    MeoOwner owner%u, control%u;\n", i, i);
        if (p->list_type == LIST_WEAK) {
            fprintf(out, "    MeoEmbeddedList *obj%u = meo_list_new_stored(&owner%u, sizeof(MeoWeakEntry *), meo_weak_entry_drop);\n"
                         "    for (size_t k = 0; k < in->n%u; ++k) {\n        if (", i, i, i);
            unsigned j = 0;
            for (Binding *q = fn->parameters; q->type != C_REPLY; q = q->next, ++j)
                if (q->list_type && q->class_type == p->class_type)
                    fprintf(out, "!meo_reply_observe(obj%u, &s->reg%u, in->a%u[k]) && ", i, j, i);
            fputs("1) goto reject;\n    }\n", out);
        } else if (text_row(p)) {
            StructType *row = text_row(p);
            const char *type = emit_c_type(row->type);
            /* Add the zeroed row to its tracked owner before any field
               acquisition. Normal managed-struct drop handles every prefix. */
            fprintf(out, "    MeoEmbeddedList *obj%u = meo_list_new_stored(&owner%u, sizeof(%s), %s);\n"
                         "    for (size_t k = 0; k < in->n%u; k += %u) {\n"
                         "        static const %s empty = {0};\n"
                         "        meo_require_list(meo_list_add_stored(obj%u, &empty));\n"
                         "        %s *row = meo_list_stored_at(obj%u, k / %u);\n",
                    i, i, type, emit_c_struct_helper(row->type, "meo_struct_drop_"),
                    i, row->reply_text_fields, type, i, type, i, row->reply_text_fields);
            unsigned j = 0;
            for (Binding *field = row->fields; field; field = field->next, ++j)
                fprintf(out, "        meo_string_append(&row->%s, meo_string_view(in->a%u[k+%u].bytes, in->a%u[k+%u].length));\n",
                        emit_c_field_name(field), i, j, i, j);
            fputs("    }\n", out);
        } else if (nested_list(p->list_type)) {
            Type element = list_element_type(nested_list_child(p->list_type));
            fprintf(out, "    MeoEmbeddedList *obj%u = meo_list_new_owner(&owner%u, &meo_embedded_list_type);\n"
                         "    for (size_t k = 0, offset = 0; k < in->m%u; ++k) {\n"
                         "        MeoOwner child;\n"
                         "        MeoEmbeddedList *row = meo_list_new_stored(&child, sizeof(%s), NULL);\n"
                         "        for (size_t j = 0; j < in->b%u[k]; ++j) {\n"
                         "            %s value = %s;\n"
                         "            meo_require_list(meo_list_add_stored(row, &value));\n"
                         "        }\n"
                         "        meo_require_list(meo_list_append_prepared(obj%u, NULL, (MeoObject *)row));\n"
                         "        meo_disarm_owner(&child);\n    }\n",
                    i, i, i, emit_c_type(element), i, emit_c_type(element),
                    reply_copy(element, emit_c_format("in->a%u[offset++]", i)), i);
        } else if (map) {
            fprintf(out, "    MeoValueMap *obj%u = meo_map_new_owner(&owner%u, &meo_map_type_%d);\n"
                         "    for (size_t k = 0; k < in->n%u; ++k) {\n"
                         "        meo_map_entry_%d entry = {0}; entry.key = %s;\n",
                    i, i, -map->id, i, -map->id, reply_copy(map->key, emit_c_format("in->a%u[k]", i)));
            if (map->value != VOID) fprintf(out, "        entry.value = %s;\n",
                    reply_copy(map->value, emit_c_format("in->b%u[k]", i)));
            fprintf(out, "        if (meo_map_at(obj%u, &entry.key)) goto reject;\n"
                         "        meo_map_require(meo_map_put(obj%u, &entry.key, &entry.header, 1));\n"
                         "    }\n", i, i);
        } else {
            Type element = list_element_type(p->list_type);
            const char *type = emit_c_type(element);
            fprintf(out, "    MeoEmbeddedList *obj%u = meo_list_new_stored(&owner%u, sizeof(%s), %s);\n"
                         "    for (size_t k = 0; k < in->n%u; ++k) {\n",
                    i, i, type, element == TEXT ? "meo_list_drop_text" : "NULL", i);
            if (element == TEXT) {
                /* Publish an initialized empty slot to the tracked owner
                   before the string copy can fail. */
                fprintf(out, "        MeoString empty = {0};\n"
                             "        meo_require_list(meo_list_add_stored(obj%u, &empty));\n"
                             "        meo_string_append(meo_list_stored_at(obj%u, k), meo_string_view(in->a%u[k].bytes, in->a%u[k].length));\n",
                        i, i, i, i);
            } else {
                fprintf(out, "        %s item = %s;\n        meo_require_list(meo_list_add_stored(obj%u, &item));\n",
                        type, reply_copy(element, emit_c_format("in->a%u[k]", i)), i);
            }
            fputs("    }\n", out);
        }
        fprintf(out, "    MeoWeakControl *v%u = meo_weak_from_owner((MeoObject *)obj%u);\n"
                     "    meo_track_weak(&control%u, &v%u);\n", i, i, i, i);
    } else if (p->type != WEAK) {
        fprintf(out, "    %s v%u = %s;\n", emit_c_type(p->type), i,
                reply_copy(p->type, emit_c_format("in->a%u", i)));
    }
}

/* The handler can populate only its fresh final parameter. Its Boolean
   is a commit decision, never a native pointer or a transferred owner. */
static void reply_fill(FILE *out, Function *fn, Binding *sink, const char *invoke) {
    MapType *map = map_type(sink->list_type);
    const char *a = emit_c_reply_array(sink);
    const char *b = map && map->value != VOID ? emit_c_reply_abi(map->value) : NULL;
    fputs("    MeoOwner result_owner, result_view;\n", out);
    if (map)
        fprintf(out, "    MeoValueMap *dest = meo_map_new_owner(&result_owner, &meo_map_type_%d);\n", -map->id);
    else if (sink->list_type == LIST_WEAK)
        fputs("    MeoEmbeddedList *dest = meo_list_new_stored(&result_owner, sizeof(MeoWeakEntry *), meo_weak_entry_drop);\n", out);
    else
        fprintf(out, "    MeoEmbeddedList *dest = meo_list_new_stored(&result_owner, sizeof(%s), NULL);\n", a);
    fprintf(out, "    MeoWeakControl *view = meo_weak_from_owner((MeoObject *)dest);\n"
                 "    meo_track_weak(&result_view, &view);\n"
                 "    MeoReplyResult *result = scratch;\n"
                 "    if (!%s || !meo_reply_stage(result, dest->count, limit, *payload, in->capacity, sizeof(%s), %s)) goto reject;\n"
                 "    for (size_t k = 0; k < dest->count; ++k) {\n",
            invoke, a, b ? emit_c_format("sizeof(%s)", b) : "0");
    if (map) {
        fprintf(out, "        meo_map_entry_%d *entry = (meo_map_entry_%d *)meo_map_ordered(dest)[k];\n"
                     "        ((%s *)result->first)[k] = entry->key;\n", -map->id, -map->id, a);
        if (b) fprintf(out, "        ((%s *)result->second)[k] = entry->value;\n", b);
    } else if (sink->list_type == LIST_WEAK) {
        fputs("        MeoObject *obj = meo_weak_target(meo_list_read_weak(dest, k));\n"
              "        if (!obj) goto reject;\n", out);
        unsigned i = 0;
        for (Binding *q = fn->parameters; q->type != C_REPLY; q = q->next, ++i)
            if (q->type == WEAK && !q->list_type && q->class_type == sink->class_type)
                fprintf(out, "        if (meo_weak_target(s->weak%u) == obj) ((uint64_t *)result->first)[k] = s->id%u;\n        else ", i, i);
        fputs("goto reject;\n", out);
    } else {
        Type type = list_element_type(sink->list_type);
        fprintf(out, "        ((%s *)result->first)[k] = %s;\n", a,
                reply_copy(type, emit_c_format("*(%s *)meo_list_stored_at(dest, k)", a)));
    }
    fputs("    }\n", out);
}

static void emit_ordered_reply(FILE *out, Function *fn, Binding *reply) {
    const char *suffix = emit_c_reply_suffix(reply);
    int text = reply->reply_output == TEXT;
    Binding *sink = reply->reply_result;
    int collection = sink->list_type != LIST_NONE;
    MapType *map_result = map_type(sink->list_type);
    int pairs = map_result && map_result->value != VOID;
    const char *answer = collection ? "MeoReplyResult" : text ? "MeoString" : emit_c_reply_abi(reply->reply_output);
    const char *result = emit_c_reply_abi(fn->external_result);
    fprintf(out, "typedef struct { MeoReplyCall base; ");
    reply_handler_type(out, reply);
    reply_environment_type(out, reply, "; ");
    fputs(";\n", out);
    unsigned i = 0;
    for (Binding *p = fn->parameters; p != reply; p = p->next, ++i)
        if (p->list_type) fprintf(out, "    MeoReplyRegistry reg%u;\n", i);
        else if (p->type == WEAK) fprintf(out, "    uint64_t id%u; MeoWeakControl *weak%u;\n", i, i);
    fprintf(out, "} MeoScope%s;\ntypedef struct {\n", suffix);
    i = 0;
    int reject = text || collection, budget = text, arrays = collection, rows = 0;
    const char *records = struct_for_type(reply->reply_output) ? emit_c_format("sizeof(%s)", answer) : "0";
    const char *args = "", *fields = "";
    for (Binding *p = reply->reply_inputs; p; p = p->next, ++i) {
        MapType *map = map_type(p->list_type);
        args = emit_c_format("%s%sv%u", args, i ? ", " : "", i);
        fields = emit_c_format("%s%sa%u", fields, i ? ", " : "", i);
        if (p->type == TEXT || p->list_type || p->runtime_type == RT_NATIVE_VIEW) {
            fprintf(out, "    const %s *a%u; uint64_t n%u;\n",
                    emit_c_reply_array(p), i, i);
            fields = emit_c_format("%s, n%u", fields, i);
            if ((map && map->value != VOID) || nested_list(p->list_type)) {
                fprintf(out, "    const %s *b%u; uint64_t m%u;\n", map ? emit_c_reply_abi(map->value) : "uint64_t", i, i);
                fields = emit_c_format("%s, b%u, m%u", fields, i, i);
            }
        } else fprintf(out, "    %s a%u;\n", emit_c_reply_abi(p->type), i);
        if (p->type == TEXT || p->type == WEAK) reject = 1;
        if (p->list_type) arrays = 1;
        if (text_row(p)) rows = budget = 1;
        if (p->type == TEXT || (value_list(p->list_type) && list_element_type(p->list_type) == TEXT)) budget = 1;
        if (struct_for_type(p->type)) records = emit_c_format("%s + sizeof(%s)", records, emit_c_reply_abi(p->type));
    }
    if (text || collection) fputs("    uint64_t capacity;\n", out);
    fprintf(out, "} MeoInput%s;\n"
                 "static void meo_reply_dispatch%s(MeoReplyCall *call, const void *raw, void *scratch) {\n"
                 "    MeoScope%s *s = (MeoScope%s *)call;\n"
                 "    const MeoInput%s *in = raw;\n"
                 "    MeoOwner *mark = meo_owners;\n", suffix, suffix, suffix, suffix, suffix);
    fprintf(out, "    _Static_assert(%s <= 20480, \"c_reply record payload exceeds 20480 bytes\");\n", records);
    /* Include the provider frame, input staging and answer copies. This
       bounds the bridge itself, independent of ordinary user call depth. */
    fprintf(out, "#ifdef MEO_STACK_BYTES\n"
                 "    _Static_assert(5 * (sizeof(MeoInput%s) + sizeof(%s)) + sizeof(MeoScope%s) + 16384 <= MEO_STACK_BYTES,"
                 " \"c_reply bridge exceeds target stack budget\");\n#endif\n", suffix, answer, suffix);
    if (budget || (arrays && reply->reply_bytes))
        fprintf(out, "    size_t budget = %u;\n", reply->reply_bytes ? reply->reply_bytes : 1048576);
    if (arrays) {
        fprintf(out, "    const size_t limit = %u;\n", reply->reply_entries ? reply->reply_entries : 1024);
        if (rows || reply->reply_bytes) fputs("    size_t *payload = &budget;\n", out);
        else fputs("    size_t array_bytes = 1048576, *payload = &array_bytes;\n", out);
    }
    i = 0;
    for (Binding *p = reply->reply_inputs; p; p = p->next, ++i) reply_check_input(out, fn, p, i);
    i = 0;
    for (Binding *p = reply->reply_inputs; p; p = p->next, ++i) reply_unpack(out, fn, p, i);
    if (collection) args = emit_c_format("%s, view", args);
    const char *invoke = emit_c_format("(s->invoke ? s->invoke(s->environment, %s) : s->handler(%s))", args, args);
    if (collection) reply_fill(out, fn, sink, invoke);
    else fprintf(out, "    *(%s *)scratch = %s;\n", answer, reply_copy(reply->reply_output, invoke));
    if (text)
        fputs("    MeoString *answer = scratch; size_t bad;\n"
              "    if (answer->length > budget || answer->length > in->capacity ||\n"
              "        !meo_string_valid_utf8(*answer, &bad)) goto reject;\n", out);
    fputs("    meo_cleanup_to(mark);\n", out);
    if (reject)
        fputs("    return;\nreject:\n    call->stopped = 1;\n    meo_cleanup_to(mark);\n", out);
    fprintf(out, "}\nstatic int meo_reply_enter%s(", suffix);
    emit_c_reply_parameters(out, reply, 1);
    fprintf(out, ") {\n    MeoInput%s in = {%s%s};\n    %s scratch = {0};\n",
            suffix, fields, pairs ? ", capacity < value_capacity ? capacity : value_capacity" :
            (text || collection) ? ", capacity" : "", answer);
    if (collection)
        fprintf(out, "    int ok = meo_reply_destinations(out, capacity, sizeof(*out), _Alignof(%s), %s, written);\n",
                emit_c_reply_array(sink), pairs ? emit_c_format("values, value_capacity, sizeof(*values), _Alignof(%s)",
                    emit_c_reply_abi(map_result->value)) : "NULL, 0, 1, 1");
    else if (text) fputs("    int ok = meo_reply_text_output(out, capacity, written);\n", out);
    else fprintf(out, "    int ok = meo_reply_range(out, 1, sizeof(*out), _Alignof(%s));\n", answer);
    if (reply->reply_inputs->runtime_type == RT_NATIVE_VIEW)
        fputs("    ok = ok && n0 <= INT64_MAX && meo_reply_range(a0, n0, 1, 1) &&\n"
              "         meo_reply_separate(a0, (size_t)n0, out, sizeof(*out));\n", out);
    fprintf(out, "    int stop = meo_reply_execute(ticket, meo_reply_dispatch%s, &in, ok ? &scratch : NULL);\n", suffix);
    if (collection) {
        fputs("    if (!stop) {\n"
              "        if (scratch.count) memcpy(out, scratch.first, scratch.count * sizeof(*out));\n", out);
        if (pairs) fputs("        if (scratch.count) memcpy(values, scratch.second, scratch.count * sizeof(*values));\n", out);
        fputs("        *written = scratch.count;\n"
              "    }\n    free(scratch.second);\n    free(scratch.first);\n", out);
    } else if (text)
        fputs("    if (!stop) {\n"
              "        if (scratch.length) memmove(out, scratch.bytes, scratch.length);\n"
              "        *written = scratch.length;\n"
              "    }\n    meo_string_release(&scratch);\n", out);
    else fputs("    if (!stop) *out = scratch;\n", out);
    fprintf(out, "    return stop;\n}\nstatic %s meo_reply_invoke%s(", emit_c_type(fn->type), suffix);
    i = 0;
    for (Binding *p = fn->parameters; p != reply; p = p->next, ++i)
        fprintf(out, "%s p%u, ", emit_c_type(p->type), i);
    reply_handler_type(out, reply);
    reply_environment_type(out, reply, ", ");
    fprintf(out, ", %s (*provider)(", result);
    for (Binding *p = fn->parameters; p != reply; p = p->next)
        fprintf(out, "%s, ", p->list_type ? "const uint64_t *, uint64_t" : emit_c_reply_abi(p->type));
    fputs("int (*)(", out);
    emit_c_reply_parameters(out, reply, 0);
    fprintf(out, "), uint64_t)) {\n    MeoScope%s scope = {.handler = handler, .invoke = invoke, .environment = environment};\n", suffix);
    i = 0;
    const char *seeds = "";
    int registries = 0;
    for (Binding *p = fn->parameters; p != reply; p = p->next, ++i) {
        if (p->list_type) {
            if (!registries++)
                fprintf(out, "    MeoOwner *mark = meo_owners;\n    size_t remaining = %u;\n",
                        reply->reply_bytes ? reply->reply_bytes : 1048576);
            fprintf(out, "    meo_reply_register(&scope.reg%u, p%u, %d, %u, &remaining);\n",
                    i, i, p->list_type == LIST_EMBED, reply->reply_entries ? reply->reply_entries : 1024);
            seeds = emit_c_format("%sscope.reg%u.ids, (uint64_t)scope.reg%u.count, ", seeds, i, i);
        } else if (p->type == WEAK) {
            fprintf(out, "    scope.weak%u = p%u;\n"
                         "    if (!(scope.id%u = meo_reply_ticket())) meo_cleanup_and_exit();\n", i, i, i);
            seeds = emit_c_format("%sscope.id%u, ", seeds, i);
        } else seeds = emit_c_format("%sp%u, ", seeds, i);
    }
    fprintf(out, "    MeoOwner cleanup;\n"
                 "    meo_track_value(&cleanup, &scope.base, meo_reply_abort_edits, NULL);\n"
                 "    meo_reply_open(&scope.base, meo_reply_dispatch%s);\n"
                 "    %s result = provider(%smeo_reply_enter%s, scope.base.ticket);\n"
                 "    meo_reply_close(&scope.base);\n%s    return %s;\n}\n",
            suffix, result, seeds, suffix, registries ? "    meo_cleanup_to(mark);\n" : "    meo_cleanup_to(cleanup.previous);\n",
            reply_copy(fn->type, "result"));
}

void emit_c_ordered_replies(FILE *out, StructType *layouts, Function *functions) {
    for (StructType *s = layouts; s; s = s->layout_next)
        if (s->reply_checked) emit_reply_record(out, s);
    for (Function *fn = functions; fn; fn = fn->next) {
        if (!fn->reachable || !reply_provider(fn)) continue;
        Binding *reply = reply_parameter(fn);
        if (!reply->reply_inputs) continue;
        Function *prior = functions;
        while (prior != fn && !(prior->reachable && reply_provider(prior) &&
               reply_parameter(prior)->reply_id == reply->reply_id)) prior = prior->next;
        if (prior == fn) emit_ordered_reply(out, fn, reply);
    }
}
