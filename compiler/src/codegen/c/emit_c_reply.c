#include "emit_c_reply.h"
#include "emit_c_names.h"
#include "emit_c_types.h"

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
                 "    _Static_assert(sizeof(%s) <= 4096, \"c_reply record exceeds 4096 bytes\");\n"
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
    fprintf(out, "%s (*handler)(", emit_c_type(reply->reply_output));
    for (Binding *p = reply->reply_inputs; p; p = p->next)
        fprintf(out, "%s%s", emit_c_type(p->type), p->next ? ", " : "");
    fputc(')', out);
}

/* Each weak registration borrows one already tracked control for this
   invocation. Index and class are fixed by the checked signature. The
   monotonic serial is shared with tickets so neither can alias the other. */
static void reply_check_input(FILE *out, Function *fn, Binding *p, unsigned i) {
    if (p->type == TEXT) {
        fprintf(out, "    if (!meo_reply_text_input(in->a%u, in->n%u, &budget)) goto reject;\n", i, i);
    } else if (p->list_type) {
        MapType *map = map_type(p->list_type);
        fprintf(out, "    if (!meo_reply_elements(in->a%u, in->n%u)) goto reject;\n", i, i);
        if (map && map->value != VOID)
            fprintf(out, "    if (in->n%u != in->m%u || !meo_reply_elements(in->b%u, in->m%u)) goto reject;\n",
                    i, i, i, i);
    } else if (p->type == WEAK) {
        fprintf(out, "    MeoWeakControl *v%u;\n", i);
        unsigned j = 0;
        for (Binding *q = fn->parameters; q->type != C_REPLY; q = q->next, ++j)
            if (q->type == WEAK && q->class_type == p->class_type)
                fprintf(out, "    if (in->a%u == s->id%u) v%u = s->weak%u;\n    else ", i, j, i, j);
        fputs("goto reject;\n", out);
    }
}

static void reply_unpack(FILE *out, Binding *p, unsigned i) {
    if (p->type == TEXT) {
        fprintf(out, "    MeoString v%u = meo_string_materialize(meo_string_view((const char *)in->a%u, in->n%u));\n"
                     "    MeoOwner t%u; meo_track_text(&t%u, &v%u);\n", i, i, i, i, i, i);
    } else if (p->list_type) {
        MapType *map = map_type(p->list_type);
        fprintf(out, "    MeoOwner owner%u, control%u;\n", i, i);
        if (map) {
            fprintf(out, "    MeoValueMap *obj%u = meo_map_new_owner(&owner%u, &meo_map_type_%d);\n"
                         "    for (size_t k = 0; k < in->n%u; ++k) {\n"
                         "        meo_map_entry_%d entry = {0}; entry.key = in->a%u[k];\n",
                    i, i, -map->id, i, -map->id, i);
            if (map->value != VOID) fprintf(out, "        entry.value = in->b%u[k];\n", i);
            fprintf(out, "        if (meo_map_at(obj%u, &entry.key)) goto reject;\n"
                         "        meo_map_require(meo_map_put(obj%u, &entry.key, &entry.header, 1));\n"
                         "    }\n", i, i);
        } else {
            fprintf(out, "    MeoEmbeddedList *obj%u = meo_list_new_stored(&owner%u, sizeof(int64_t), NULL);\n"
                         "    for (size_t k = 0; k < in->n%u; ++k)\n"
                         "        meo_require_list(meo_list_add_stored(obj%u, &in->a%u[k]));\n", i, i, i, i, i);
        }
        fprintf(out, "    MeoWeakControl *v%u = meo_weak_from_owner((MeoObject *)obj%u);\n"
                     "    meo_track_weak(&control%u, &v%u);\n", i, i, i, i);
    } else if (p->type != WEAK) {
        fprintf(out, "    %s v%u = %s;\n", emit_c_type(p->type), i,
                reply_copy(p->type, emit_c_format("in->a%u", i)));
    }
}

static void emit_ordered_reply(FILE *out, Function *fn, Binding *reply) {
    const char *suffix = emit_c_reply_suffix(reply);
    int text = reply->reply_output == TEXT;
    const char *answer = text ? "MeoString" : emit_c_reply_abi(reply->reply_output);
    const char *result = emit_c_reply_abi(fn->external_result);
    fprintf(out, "typedef struct { MeoReplyCall base; ");
    reply_handler_type(out, reply);
    fputs(";\n", out);
    unsigned i = 0;
    for (Binding *p = fn->parameters; p != reply; p = p->next, ++i)
        if (p->type == WEAK) fprintf(out, "    uint64_t id%u; MeoWeakControl *weak%u;\n", i, i);
    fprintf(out, "} MeoScope%s;\ntypedef struct {\n", suffix);
    i = 0;
    int reject = text, budget = text;
    const char *args = "", *fields = "";
    for (Binding *p = reply->reply_inputs; p; p = p->next, ++i) {
        MapType *map = map_type(p->list_type);
        args = emit_c_format("%s%sv%u", args, i ? ", " : "", i);
        fields = emit_c_format("%s%sa%u", fields, i ? ", " : "", i);
        if (p->type == TEXT || p->list_type) {
            fprintf(out, "    const %s *a%u; uint64_t n%u;\n",
                    p->type == TEXT ? "uint8_t" : "int64_t", i, i);
            fields = emit_c_format("%s, n%u", fields, i);
            if (map && map->value != VOID) {
                fprintf(out, "    const int64_t *b%u; uint64_t m%u;\n", i, i);
                fields = emit_c_format("%s, b%u, m%u", fields, i, i);
            }
        } else fprintf(out, "    %s a%u;\n", emit_c_reply_abi(p->type), i);
        if (p->type == TEXT || p->type == WEAK) reject = 1;
        if (p->type == TEXT) budget = 1;
    }
    if (text) fputs("    uint64_t capacity;\n", out);
    fprintf(out, "} MeoInput%s;\n"
                 "static void meo_reply_dispatch%s(MeoReplyCall *call, const void *raw, void *scratch) {\n"
                 "    MeoScope%s *s = (MeoScope%s *)call;\n"
                 "    const MeoInput%s *in = raw;\n"
                 "    MeoOwner *mark = meo_owners;\n", suffix, suffix, suffix, suffix, suffix);
    if (budget) fputs("    size_t budget = 1048576;\n", out);
    i = 0;
    for (Binding *p = reply->reply_inputs; p; p = p->next, ++i) reply_check_input(out, fn, p, i);
    i = 0;
    for (Binding *p = reply->reply_inputs; p; p = p->next, ++i) reply_unpack(out, p, i);
    fprintf(out, "    *(%s *)scratch = %s;\n", answer,
            reply_copy(reply->reply_output, emit_c_format("s->handler(%s)", args)));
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
            suffix, fields, text ? ", capacity" : "", answer);
    if (text) fputs("    int ok = meo_reply_text_output(out, capacity, written);\n", out);
    else fprintf(out, "    int ok = meo_reply_range(out, 1, sizeof(*out), _Alignof(%s));\n", answer);
    fprintf(out, "    int stop = meo_reply_execute(ticket, meo_reply_dispatch%s, &in, ok ? &scratch : NULL);\n", suffix);
    if (text)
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
    fprintf(out, ", %s (*provider)(", result);
    for (Binding *p = fn->parameters; p != reply; p = p->next)
        fprintf(out, "%s, ", emit_c_reply_abi(p->type));
    fputs("int (*)(", out);
    emit_c_reply_parameters(out, reply, 0);
    fprintf(out, "), uint64_t)) {\n    MeoScope%s scope = {.handler = handler};\n", suffix);
    i = 0;
    const char *seeds = "";
    for (Binding *p = fn->parameters; p != reply; p = p->next, ++i) {
        if (p->type == WEAK) {
            fprintf(out, "    scope.weak%u = p%u;\n"
                         "    if (!(scope.id%u = meo_reply_ticket())) meo_cleanup_and_exit();\n", i, i, i);
            seeds = emit_c_format("%sscope.id%u, ", seeds, i);
        } else seeds = emit_c_format("%sp%u, ", seeds, i);
    }
    fprintf(out, "    meo_reply_open(&scope.base, meo_reply_dispatch%s);\n"
                 "    %s result = provider(%smeo_reply_enter%s, scope.base.ticket);\n"
                 "    meo_reply_close(&scope.base);\n    return %s;\n}\n",
            suffix, result, seeds, suffix, reply_copy(fn->type, "result"));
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
