/* Private to emit_c_debug.c. Intern storage shapes before visiting their
   children. All links are invocation-arena allocations. No local binding or
   scratch address survives lowering. Recursive fields just refer back by ID. */
#ifndef MEO_EMIT_C_TASK_GRAPH_H
#define MEO_EMIT_C_TASK_GRAPH_H

typedef struct DebugTaskType {
    Type storage;
    Class *object;
    int collection;
    unsigned kind, callable_role;
    size_t id, first, count;
    const char *width, *payload, *tag, *detail;
    struct DebugTaskType *next;
} DebugTaskType;

static size_t debug_task_type(EmitCDebug *d, Binding *b) {
    Type type = b->type;
    Class *object = b->class_type;
    int collection = b->list_type;
    unsigned kind = MEO_TASK_OPAQUE;
    StructType *st = struct_for_type(base_value_type(type));
    if (b->runtime_type == RT_NATIVE_RESOURCE && b->resource_mode == RESOURCE_LOCAL &&
        (type == OBJECT || type == EMBEDDED))
        kind = MEO_TASK_RESOURCE;
    else if (!b->native_pointer && !b->exception_value && b->runtime_type == RT_NONE) {
        if (collection && map_or_set_tag(collection))
            kind = map_type(collection)->value == VOID ? MEO_TASK_SET : MEO_TASK_MAP;
        else if (collection) kind = MEO_TASK_LIST;
        else if (object && !object->interface_type) kind = MEO_TASK_OBJECT;
        else if (st && st->callable_type) kind = MEO_TASK_CALLABLE;
        else kind = debug_scalar_kind(base_value_type(type));
    }
    if (kind >= MEO_TASK_OBJECT && kind <= MEO_TASK_RESOURCE) type = OBJECT;
    unsigned role = MEO_DEBUG_OWNERSHIP_VALUE;
    if (kind == MEO_TASK_CALLABLE) {
        if (b->closure_owner) role = MEO_DEBUG_OWNERSHIP_STRONG;
        else if (b->declaration.written_role == 'w') role = MEO_DEBUG_OWNERSHIP_WEAK;
    }
    for (DebugTaskType *n = d->task_types; n; n = n->next)
        if (n->kind == kind && n->callable_role == role && n->storage == type && n->object == object &&
            n->collection == collection) return n->id;
    DebugTaskType *n = allocate(sizeof(*n));
    n->id = ++d->task_type_count;
    n->storage = type;
    n->object = object;
    n->collection = collection;
    n->kind = kind;
    n->callable_role = role;
    n->width = n->payload = n->tag = n->detail = "0";
    if (d->task_tail) d->task_tail->next = n;
    else d->task_types = n;
    d->task_tail = n;
    return n->id;
}

static void debug_task_edge(EmitCDebug *d, FILE *out, Binding *b, const char *name,
                            const char *offset, const char *extra) {
    const char *type = b->runtime_type == RT_NATIVE_RESOURCE ? "NativeResource" :
        b->class_type || b->list_type ? emit_c_lowering_reference_type_name(b->class_type, b->list_type) :
        type_name(b->type);
    fprintf(out, "    {%zu,%u,%s,(uintptr_t)%s,%zu,(uintptr_t)%s,%zu,%s},\n",
            debug_task_type(d, b), (unsigned)debug_binding_ownership(b), offset,
            emit_c_quoted_text(name, name+strlen(name)), strlen(name),
            emit_c_quoted_text(type, type+strlen(type)), strlen(type), extra);
    ++d->task_edge_count;
}

static void debug_task_members(EmitCDebug *d, FILE *out, Binding *fields, const char *tag) {
    for (Binding *b = fields; b; b = b->next) {
        if (!b->name || !*b->name) continue;
        const char *offset = emit_c_format("__builtin_offsetof(%s,%s)", tag, emit_c_field_name(b));
        if (b->callable_signature && b->type == EMBEDDED) {
            Binding callback = {.type = b->callable_signature->type};
            debug_task_edge(d, out, &callback, b->name,
                emit_c_format("__builtin_offsetof(%s,%s)", tag, emit_c_name("meo_callback_", b->name)), offset);
        } else debug_task_edge(d, out, b, b->name, offset, "0");
    }
}

static void debug_task_children(EmitCDebug *d, FILE *out, DebugTaskType *n) {
    Type base = base_value_type(n->storage);
    int tag = n->collection;
    if (n->kind == MEO_TASK_OPAQUE) return;
    if (n->kind == MEO_TASK_LIST) {
        Binding item = {0};
        if (value_list(tag)) {
            item.type = list_element_type(tag);
            n->width = emit_c_format("sizeof(%s)", emit_c_type(item.type));
        } else {
            item.type = weak_list(tag) ? WEAK : EMBEDDED;
            item.class_type = n->object;
            if (nested_list(tag)) item.list_type = nested_list_child(tag);
            n->width = "sizeof(void *)";
        }
        n->tag = "(uintptr_t)&meo_embedded_list_type";
        n->payload = "__builtin_offsetof(MeoEmbeddedList,items)";
        debug_task_edge(d, out, &item, "item", "0", "0");
    } else if (n->kind == MEO_TASK_MAP || n->kind == MEO_TASK_SET) {
        MapType *m = map_type(tag);
        const char *entry = emit_c_map_entry_type(m);
        n->width = emit_c_format("sizeof(%s)", entry);
        n->payload = "__builtin_offsetof(MeoValueMap,type)";
        n->tag = "(uintptr_t)&meo_value_map_type";
        n->detail = emit_c_format("(uintptr_t)&meo_map_type_%d", -tag);
        Binding key = {.type=m->key, .class_type=m->key_referent, .list_type=m->key_collection};
        debug_task_edge(d, out, &key, "key", emit_c_format("__builtin_offsetof(%s,key)", entry),
            m->key == WEAK ? emit_c_format("__builtin_offsetof(%s,weak_entry)", entry) : "0");
        if (m->value != VOID) {
            Binding value = {.type=m->value, .class_type=m->referent, .list_type=m->value_collection};
            debug_task_edge(d, out, &value, "value", m->value == EMBEDDED ?
                "__builtin_offsetof(MeoMapEntry,owned)" : emit_c_format("__builtin_offsetof(%s,value)", entry), "0");
        }
    } else if (n->kind == MEO_TASK_RESOURCE) {
        n->tag = "(uintptr_t)&meo_native_resource_type";
        n->payload = "__builtin_offsetof(MeoNativeResource,handle)";
        n->detail = "__builtin_offsetof(MeoNativeResource,view_epoch)";
    } else if (n->kind == MEO_TASK_OBJECT) {
        const char *name = emit_c_symbol("meo_class_", n->object->name);
        n->width = emit_c_format("sizeof(%s)", name);
        n->tag = emit_c_format("(uintptr_t)&%s_type", name);
        /* The base subobject starts at byte zero. */
        for (Class *c = n->object; c; c = c->base)
            debug_task_members(d, out, c->fields, emit_c_symbol("meo_class_", c->name));
    } else {
        n->width = emit_c_format("sizeof(%s)", emit_c_type(n->storage));
        if (base != n->storage)
            n->payload = emit_c_format("__builtin_offsetof(%s,value)", emit_c_type(n->storage));
        if (n->kind == MEO_TASK_STRUCT) {
            StructType *layout = struct_for_type(base);
            if (layout->receive_payload) n->detail = "1";
            debug_task_members(d, out, layout->fields, emit_c_type(base));
        }
        if (n->kind == MEO_TASK_CALLABLE) {
            n->detail = emit_c_format("%u", n->callable_role);
            /* Match a live environment by its compiler-generated type tag.
               Never inspect or call the function pointer. */
            for (Class *c = meo_context->classes; c; c = c->next) {
                if (!c->generated_closure || !c->methods || c->methods->task_body ||
                    c->methods->closure_signature != struct_for_type(base)) continue;
                Binding env = {.type = OBJECT, .class_type = c};
                debug_task_edge(d, out, &env, "captures",
                    emit_c_format("(uintptr_t)&%s_type", emit_c_symbol("meo_class_", c->name)), "0");
            }
        }
    }
}

static void debug_task_graph(EmitCDebug *d, FILE *out) {
    fputs("#ifdef MEO_DEBUG_TASKS\nstatic const uint64_t meo_debug_edges[]", out);
    fprintf(out, "[%d] = {\n", MEO_TASK_EDGE_WORDS);
    for (DebugTaskType *n = d->task_types; n; n = n->next) {
        n->first = d->task_edge_count;
        debug_task_children(d, out, n);
        n->count = d->task_edge_count - n->first;
    }
    if (!d->task_edge_count) fputs("    {0}\n", out);
    fprintf(out, "};\nstatic const uint64_t meo_debug_types[][%d] = {\n", MEO_TASK_TYPE_WORDS);
    for (DebugTaskType *n = d->task_types; n; n = n->next)
        fprintf(out, "    {%u,%s,%s,%zu,%zu,%s,%s},\n", n->kind, n->width, n->payload,
                n->first, n->count, n->tag, n->detail);
    if (!d->task_type_count) fputs("    {0}\n", out);
    fprintf(out, "};\nstatic const uint64_t meo_debug_graph[4] = {"
            "(uintptr_t)meo_debug_types,%zu,(uintptr_t)meo_debug_edges,%zu};\n#endif\n",
            d->task_type_count, d->task_edge_count);
}
#endif
