#include "emit_c_struct.h"
#include "emit_c_literals.h"
#include "emit_c_lowering.h"
#include "emit_c_map.h"
#include "emit_c_names.h"
#include "emit_c_types.h"
#include "emit_c_values.h"
#include <string.h>

static const char *collection_helper(int tag, const char *operation) {
    return emit_c_format("meo_%s_%s_%d", operation, map_or_set_tag(tag) ? "map" : "list", map_or_set_tag(tag) ? -tag : tag);
}

static const char *collection_copy_name(int tag) {
    return collection_helper(tag, "copy");
}

static void compare_member(FILE *out, Type type, int tag, const char *a, const char *b) {
    const char *same;
    if (type == EMBEDDED)
        same = emit_c_format("%s(%s, %s)", collection_helper(tag, "equal"), a, b);
    else if (type == WEAK)
        same = emit_c_format("meo_weak_target(%s) == meo_weak_target(%s)", a, b);
    else
        same = emit_c_value_equality(emit_c_unpack_storage((Value){a, type}, NULL),
                                     emit_c_unpack_storage((Value){b, type}, NULL));
    fprintf(out, "    if (!(%s)) return 0;\n", same);
}

static void emit_collection_equality(FILE *out, int tag, MapType *map) {
    const char *type = map ? "MeoValueMap" : "MeoEmbeddedList";
    fprintf(out, "static int %s(MeoObject *left, MeoObject *right) {\n"
                 "    if (!left || !right) return left == right;\n"
                 "    %s *a = (%s *)left, *b = (%s *)right;\n"
                 "    if (a->count != b->count) return 0;\n"
                 "    for (size_t i = 0; i < a->count; ++i) {\n",
            collection_helper(tag, "equal"), type, type, type);
    if (map) {
        const char *entry = emit_c_map_entry_type(map);
        fprintf(out, "        %s *x = (%s *)meo_map_ordered(a)[i], *y = (%s *)meo_map_ordered(b)[i];\n",
                entry, entry, entry);
        compare_member(out, map->key, map->key_collection, "x->key", "y->key");
        if (map->value != VOID) {
            const char *slot = map->value == EMBEDDED ? "header.owned" :
                               map->value == WEAK ? "value->block" : "value";
            compare_member(out, map->value, map->value_collection,
                           emit_c_format("x->%s", slot), emit_c_format("y->%s", slot));
        }
    } else if (weak_list(tag)) {
        compare_member(out, WEAK, 0, "meo_list_read_weak(a, i)", "meo_list_read_weak(b, i)");
    } else if (nested_list(tag)) {
        compare_member(out, EMBEDDED, nested_list_child(tag), "a->items[i]", "b->items[i]");
    } else {
        Type element = list_element_type(tag);
        compare_member(out, element, 0, emit_c_format("((%s *)a->storage)[i]", emit_c_type(element)),
                       emit_c_format("((%s *)b->storage)[i]", emit_c_type(element)));
    }
    fputs("    }\n    return 1;\n}\n\n", out);
}

static void copy_collection_value(FILE *out, Type type, const char *to, const char *from, int *id) {
    if (emit_c_managed_struct(type))
        fprintf(out, "        %s = %s(%s);\n", to, emit_c_struct_helper(type, "meo_struct_copy_"), from);
    else if (type == TEXT)
        fprintf(out, "        %s = meo_string_copy(%s);\n", to, from);
    else {
        fprintf(out, "        %s = %s;\n", to, from);
        if (type == NULL_TEXT)
            fprintf(out, "        %s.value = meo_string_copy((%s).value);\n", to, from);
    }
    emit_c_track_storage(out, id, to, type);
}

static void emit_list_copy(FILE *out, int tag) {
    fputs("    MeoEmbeddedList *src = (MeoEmbeddedList *)source;\n", out);
    if (stored_list(tag))
        fprintf(out, "    MeoEmbeddedList *dst = meo_list_new_stored(&owner, %s);\n",
                emit_c_lowering_list_storage_arguments(tag));
    else
        fputs("    MeoEmbeddedList *dst = meo_list_new_owner(&owner, src->element_type);\n", out);
    fputs("    meo_require_list(meo_list_reserve(dst, src->count));\n"
          "    for (size_t i = 0; i < src->count; ++i) {\n", out);
    if (weak_list(tag)) {
        fputs("        MeoWeakControl *weak = meo_weak_copy(meo_list_read_weak(src, i));\n"
              "        MeoOwner guard;\n        meo_track_weak(&guard, &weak);\n"
              "        meo_require_list(meo_list_add_weak(dst, &weak));\n", out);
    } else if (nested_list(tag)) {
        fprintf(out, "        MeoObject *child = %s(src->items[i]);\n"
                     "        MeoOwner guard;\n        meo_track_owner(&guard, child);\n"
                     "        meo_require_list(meo_list_append_prepared(dst, NULL, child));\n"
                     "        meo_disarm_owner(&guard);\n", collection_copy_name(nested_list_child(tag)));
    } else {
        Type type = list_element_type(tag);
        int id = 0;
        fprintf(out, "        %s item;\n", emit_c_type(type));
        copy_collection_value(out, type, "item", emit_c_format("((%s *)src->storage)[i]", emit_c_type(type)), &id);
        fputs("        meo_require_list(meo_list_add_stored(dst, &item));\n", out);
        emit_c_clear_moved_storage(out, "item", type);
    }
    fputs("        meo_cleanup_to(&owner);\n    }\n", out);
}

static void emit_map_copy(FILE *out, MapType *map) {
    const char *entry = emit_c_map_entry_type(map);
    int id = 0;
    fprintf(out, "    MeoValueMap *src = (MeoValueMap *)source;\n"
                 "    MeoValueMap *dst = meo_map_new_owner(&owner, src->type);\n"
                 "    for (size_t i = 0; i < src->count; ++i) {\n"
                 "        %s *old = (%s *)meo_map_ordered(src)[i];\n", entry, entry);
    if (map->value == VOID && map->key != EMBEDDED) {
        fputs("        meo_map_require(src->type->copy_set_entry(dst, &old->header));\n    }\n", out);
        return;
    }
    fprintf(out, "        %s item = {0};\n", entry);
    if (map->key == EMBEDDED)
        fprintf(out, "        item.key = %s(old->key);\n"
                     "        MeoOwner key;\n        meo_track_owner(&key, item.key);\n",
                collection_copy_name(map->key_collection));
    else if (map->key == WEAK)
        fputs("        item.key = meo_weak_copy(old->key);\n"
              "        MeoOwner key;\n        meo_track_weak(&key, &item.key);\n", out);
    else
        copy_collection_value(out, map->key, "item.key", "old->key", &id);
    if (map->value == EMBEDDED)
        fprintf(out, "        MeoOwner value;\n        meo_track_owner(&value, %s(old->header.owned));\n",
                collection_copy_name(map->value_collection));
    else if (map->value == WEAK)
        fputs("        MeoWeakControl *weak = meo_weak_copy(old->value->block);\n"
              "        MeoOwner value;\n        meo_track_weak(&value, &weak);\n", out);
    else if (map->value != VOID)
        copy_collection_value(out, map->value, "item.value", "old->value", &id);

    const char *key = emit_c_format("offsetof(%s, weak_entry), &item.key", entry);
    const char *value = emit_c_format("offsetof(%s, value), &weak", entry);
    if (map->key == EMBEDDED && map->value == WEAK)
        fprintf(out, "        meo_map_require(meo_map_put_embedded_key_weak(dst, &item.key, &item.header, &key, %s));\n", value);
    else if (map->key == EMBEDDED)
        fprintf(out, "        meo_map_require(meo_map_put_embedded_key(dst, &item.key, &item.header, &key, %s, 1));\n",
                map->value == EMBEDDED ? "&value" : "NULL");
    else if (map->key == WEAK && map->value == EMBEDDED)
        fprintf(out, "        meo_map_require(meo_map_put_weak_embedded(dst, &item.header, %s, &value, 0));\n", key);
    else if (map->key == WEAK && map->value == WEAK)
        fprintf(out, "        meo_map_require(meo_map_put_weak_pair(dst, &item.header, 1, %s, %s));\n", key, value);
    else if (map->key == WEAK)
        fprintf(out, "        meo_map_require(meo_map_put_weak_key(dst, &item.header, 1, %s));\n", key);
    else if (map->value == EMBEDDED)
        fputs("        meo_map_require(meo_map_put_embedded(dst, &item.key, &item.header, &value, 0));\n", out);
    else if (map->value == WEAK)
        fprintf(out, "        meo_map_require(meo_map_put_weak(dst, &item.key, &item.header, 1, %s));\n", value);
    else
        fputs("        meo_map_require(meo_map_put(dst, &item.key, &item.header, 1));\n", out);
    fprintf(out, "        item = (%s){0};\n        meo_cleanup_to(&owner);\n    }\n", entry);
}

typedef struct CollectionCopy {
    int tag;
    struct CollectionCopy *next;
} CollectionCopy;

static void emit_collection_copy(FILE *out, int tag, CollectionCopy **done) {
    for (CollectionCopy *copy = *done; copy; copy = copy->next)
        if (copy->tag == tag)
            return;
    CollectionCopy *copy = allocate(sizeof(*copy));
    *copy = (CollectionCopy){tag, *done};
    *done = copy;
    MapType *map = map_or_set_tag(tag) ? map_type(tag) : NULL;
    if (map && map->key == EMBEDDED)
        emit_collection_copy(out, map->key_collection, done);
    if (map && map->value == EMBEDDED)
        emit_collection_copy(out, map->value_collection, done);
    if (nested_list(tag) && !weak_list(tag))
        emit_collection_copy(out, nested_list_child(tag), done);
    fprintf(out, "static MeoObject *%s(MeoObject *source) {\n"
                 "    if (!source) return NULL;\n    MeoOwner owner;\n", collection_copy_name(tag));
    if (map)
        emit_map_copy(out, map);
    else
        emit_list_copy(out, tag);
    fputs("    meo_disarm_owner(&owner);\n    return owner.object;\n}\n\n", out);
    emit_collection_equality(out, tag, map);
}

static void emit_collection_visitors(FILE *out) {
    fputs("#ifdef MEO_RUNTIME_VALIDATE\n"
          "static void meo_visit_collection_values(MeoObject *obj, MeoWeakReferenceVisitor visit) {\n"
          "    if (obj->type == &meo_embedded_list_type) {\n"
          "        MeoEmbeddedList *list = (MeoEmbeddedList *)obj;\n", out);
    for (StructType *s = meo_context->struct_layouts; s; s = s->layout_next) {
        if (!s->managed || !emit_c_has_callable_weak_references(s))
            continue;
        Type types[] = {s->type, nullable_type(s->type)};
        for (int i = 0; i < 2 && types[i]; ++i)
            fprintf(out, "        if (list->drop_element == %s)\n"
                         "            for (size_t i = 0; i < list->count; ++i)\n"
                         "                %s(list->storage + i * list->element_size, visit);\n",
                    emit_c_struct_helper(types[i], "meo_struct_drop_"), emit_c_struct_weak_visitor(types[i]));
    }
    fputs("    }\n", out);
    for (MapType *map = meo_context->map_types; map; map = map->next) {
        const char *visitor = emit_c_struct_weak_visitor(map->value);
        if (!equal(visitor, "NULL"))
            fprintf(out, "    if (obj->type == &meo_value_map_type && ((MeoValueMap *)obj)->type == &meo_map_type_%d) {\n"
                         "        MeoValueMap *map = (MeoValueMap *)obj;\n"
                         "        for (size_t i = 0; i < map->count; ++i)\n"
                         "            %s(&((%s *)meo_map_ordered(map)[i])->value, visit);\n    }\n",
                    -map->id, visitor, emit_c_map_entry_type(map));
    }
    fputs("}\n#endif\n", out);
}

void emit_c_struct_collection_copies(FILE *out) {
    emit_collection_visitors(out);
    CollectionCopy *done = NULL;
    for (Class *owner = meo_context->classes; owner; owner = owner->next)
        if (owner->copy_depth > 0)
            for (Binding *field = owner->fields; field; field = field->next)
                if (field->type == EMBEDDED && field->list_type)
                    emit_collection_copy(out, field->list_type, &done);
    for (StructType *s = meo_context->struct_layouts; s; s = s->layout_next)
        for (Binding *field = s->fields; field; field = field->next)
            if (field->type == EMBEDDED)
                emit_collection_copy(out, field->list_type, &done);
}

/* The root has already been registered by meo_new_owner. Attach each
   fresh child before any fallible field work. A failed copy is then
   covered by the ordinary partial-construction unwind. */
void emit_c_class_copies(FILE *out) {
    StructType *invalid = find_struct((Token){NAME, "InvalidCastException"});
    for (Class *owner = meo_context->classes; owner; owner = owner->next) {
        if (owner->copy_depth <= 0) continue;
        const char *type = emit_c_symbol("meo_class_", owner->name);
        fprintf(out, "static void %s(%s *, const %s *, const char *, int, int);\n",
                emit_c_symbol("meo_copy_fields_", owner->name), type, type);
    }
    for (Class *owner = meo_context->classes; owner; owner = owner->next) {
        if (owner->copy_depth <= 0) continue;
        const char *type = emit_c_symbol("meo_class_", owner->name);
        /* The base portion of a derived instance shares the header.
           A subclass starts with its base, so reach its header through
           the complete object. Only roots and children need an exact type. */
        fprintf(out, "static void %s(%s *dst, const %s *src, const char *path, int line, int exact) {\n"
                     "    if (exact && ((const MeoObject *)src)->type != &%s_type)\n"
                     "        %s((%s){0}, path, line);\n",
                emit_c_symbol("meo_copy_fields_", owner->name), type, type, type,
                emit_c_symbol("meo_throw_", invalid->name), emit_c_type(invalid->type));
        if (owner->base)
            fprintf(out, "    %s(&dst->base, &src->base, path, line, 0);\n",
                    emit_c_symbol("meo_copy_fields_", owner->base->name));
        for (Binding *field = owner->fields; field; field = field->next) {
            const char *member = emit_c_name("meo_field_", field->name);
            const char *to = emit_c_format("dst->%s", member);
            const char *from = emit_c_format("src->%s", member);
            if (field->type == WEAK) {
                fprintf(out, "    %s = meo_weak_copy(%s);\n", to, from);
            } else if (field->type == EMBEDDED && field->list_type) {
                fprintf(out, "    if (%s) meo_commit_child((MeoObject *)dst, &%s, %s(%s));\n",
                        from, to, collection_copy_name(field->list_type), from);
            } else if (field->type == EMBEDDED) {
                const char *child = emit_c_symbol("meo_class_", field->class_type->name);
                fprintf(out, "    if (%s) {\n"
                             "        meo_require_embedded(meo_embedded_create((MeoObject *)dst, &%s, &%s_type));\n"
                             "        %s((%s *)%s, (const %s *)%s, path, line, 1);\n    }\n",
                        from, to, child, emit_c_symbol("meo_copy_fields_", field->class_type->name),
                        child, to, child, from);
            } else if (base_value_type(field->type) == TEXT) {
                if (field->type == NULL_TEXT)
                    fprintf(out, "    %s.present = %s.present;\n", to, from);
                fprintf(out, "    %s = meo_string_copy(%s);\n",
                        emit_c_text_slot(to, field->type), emit_c_text_slot(from, field->type));
            } else if (emit_c_managed_struct(field->type)) {
                fprintf(out, "    if (!%s(&%s, &%s)) meo_string_failure();\n",
                        emit_c_struct_helper(field->type, "meo_struct_try_copy_"), to, from);
            } else {
                fprintf(out, "    %s = %s;\n", to, from);
            }
        }
        fputs("}\n", out);
    }
}

static void emit_managed_struct(FILE *output, StructType *structure, const char *name) {
    Type type = structure->type;
    const char *drop = emit_c_struct_helper(type, "meo_struct_drop_");
    const char *try_copy = emit_c_struct_helper(type, "meo_struct_try_copy_");
    for (Binding *field = structure->fields; field; field = field->next)
        if (field->type == EMBEDDED)
            fprintf(output, "static MeoObject *%s(MeoObject *);\nstatic int %s(MeoObject *, MeoObject *);\n",
                    collection_copy_name(field->list_type), collection_helper(field->list_type, "equal"));
    fprintf(output, "static void %s(void *slot) {\n    %s *value = slot;\n", drop, name);
    for (Binding *field = structure->fields; field; field = field->next) {
        const char *slot = emit_c_format("value->%s", emit_c_name("meo_field_", field->name));
        if (field->type == WEAK)
            fprintf(output, "    meo_weak_replace(&%s, NULL);\n", slot);
        else if (field->type == EMBEDDED)
            fprintf(output, "    meo_embedded_clear(&%s);\n", slot);
        else
            emit_c_drop_storage(output, slot, field->type);
    }
    fputs("}\n\n", output);

    /* Keep both operands untouched until every field has been copied. */
    fprintf(output, "static int %s(%s *destination, const %s *source) {\n"
                    "    %s staged = {0};\n", try_copy, name, name, name);
    /* Collection allocations can unwind the entire cleanup stack. */
    fprintf(output, "    MeoOwner guard;\n    meo_track_value(&guard, &staged, %s, NULL);\n", drop);
    for (Binding *field = structure->fields; field; field = field->next) {
        const char *member = emit_c_name("meo_field_", field->name);
        const char *staged = emit_c_format("staged.%s", member);
        const char *source = emit_c_format("source->%s", member);
        if (field->type == WEAK) {
            fprintf(output, "    if (%s && !meo_weak_retain(%s)) goto failed;\n    %s = %s;\n",
                    source, source, staged, source);
        } else if (field->type == EMBEDDED) {
            fprintf(output, "    %s = %s(%s);\n", staged, collection_copy_name(field->list_type), source);
        } else if (base_value_type(field->type) == TEXT) {
            if (field->type == NULL_TEXT)
                fprintf(output, "    %s.present = %s.present;\n", staged, source);
            fprintf(output, "    if (!meo_string_try_clone(&%s, %s)) goto failed;\n",
                    emit_c_text_slot(staged, field->type), emit_c_text_slot(source, field->type));
        } else if (emit_c_managed_struct(field->type)) {
            fprintf(output, "    if (!%s(&%s, &%s)) goto failed;\n",
                    emit_c_struct_helper(field->type, "meo_struct_try_copy_"), staged, source);
        } else {
            fprintf(output, "    %s = %s;\n", staged, source);
        }
    }
    fprintf(output, "    meo_disarm_owner(&guard);\n    %s(destination);\n    *destination = staged;\n    return 1;\n"
                    "failed:\n    meo_release_owner();\n    return 0;\n}\n\n", drop);
    fprintf(output, "static %s %s(%s source) {\n    %s copy = {0};\n"
                    "    if (!%s(&copy, &source)) meo_string_failure();\n    return copy;\n}\n\n",
            name, emit_c_struct_helper(type, "meo_struct_copy_"), name, name, try_copy);
    fprintf(output, "static %s %s(%s *slot) {\n    %s value = *slot;\n"
                    "    *slot = (%s){0};\n    return value;\n}\n\n",
            name, emit_c_struct_helper(type, "meo_struct_take_"), name, name, name);
    if (emit_c_has_callable_weak_references(structure)) {
        fprintf(output, "static void %s(void *payload, MeoWeakReferenceVisitor visit) {\n"
                        "    %s *value = payload;\n",
                emit_c_struct_weak_visitor(type), name);
        for (Binding *field = structure->fields; field; field = field->next) {
            StructType *nested = struct_for_type(base_value_type(field->type));
            if (field->type == WEAK)
                fprintf(output, "    visit(value->%s);\n", emit_c_field_name(field));
            else if (nested && emit_c_has_callable_weak_references(nested))
                fprintf(output, "    %s(&value->%s, visit);\n",
                        emit_c_struct_weak_visitor(field->type), emit_c_name("meo_field_", field->name));
        }
        fputs("}\n\n", output);
    }
}

static void emit_callable_type(FILE *output, StructType *callable, const char *name) {
    fprintf(output, "typedef struct %s {\n"
                    "    MeoWeakControl *target;\n"
                    "    %s (*invoke)(MeoWeakControl *",
            name, emit_c_type(callable->callable_result));
    for (CallableParameter *parameter = callable->callable_parameters;
         parameter; parameter = parameter->next)
        fprintf(output, ", %s", emit_c_type(parameter->type));
    fprintf(output, ");\n} %s;\n", name);

    fprintf(output, "static void %s(void *payload) {\n"
                    "    %s *value = payload;\n"
                    "    meo_weak_release(value->target);\n"
                    "    *value = (%s){0};\n"
                    "}\n\n",
            emit_c_struct_helper(callable->type, "meo_struct_drop_"), name, name);
    fprintf(output, "static int %s(%s *destination, const %s *source) {\n"
                    "    %s staged = *source;\n"
                    "    if (staged.target && !meo_weak_retain(staged.target)) return 0;\n"
                    "    %s(destination);\n"
                    "    *destination = staged;\n"
                    "    return 1;\n"
                    "}\n\n",
            emit_c_struct_helper(callable->type, "meo_struct_try_copy_"), name, name, name,
            emit_c_struct_helper(callable->type, "meo_struct_drop_"));
    fprintf(output, "static %s %s(%s source) {\n"
                    "    %s copy = {0};\n"
                    "    if (!%s(&copy, &source)) meo_weak_failure();\n"
                    "    return copy;\n"
                    "}\n\n",
            name, emit_c_struct_helper(callable->type, "meo_struct_copy_"), name, name,
            emit_c_struct_helper(callable->type, "meo_struct_try_copy_"));
    fprintf(output, "static %s %s(%s *slot) {\n"
                    "    %s value = *slot;\n"
                    "    *slot = (%s){0};\n"
                    "    return value;\n"
                    "}\n\n",
            name, emit_c_struct_helper(callable->type, "meo_struct_take_"), name, name, name);
    fprintf(output, "static int %s(%s left, %s right) {\n"
                    "    return left.target == right.target && left.invoke == right.invoke;\n"
                    "}\n\n",
            emit_c_symbol("meo_struct_equal_", callable->name), name, name);
    fprintf(output, "static void %s(void *payload, MeoWeakReferenceVisitor visit) {\n"
                    "    visit(((%s *)payload)->target);\n"
                    "}\n\n",
            emit_c_struct_weak_visitor(callable->type), name);
}

static void native_typedef(FILE *output, StructType *structure, const char *name) {
    if (structure->native_alias)
        fprintf(output, "typedef %s %s;\n", structure->native_alias, name);
    else
        fprintf(output, "typedef struct %s %s;\n", structure->name.text, name);
}

void emit_c_struct(FILE *output, StructType *structure) {
    if (structure->native_opaque) {
        native_typedef(output, structure, emit_c_type(structure->type));
        return;
    }
    if (structure->enum_type)
        return;
    const char *name = emit_c_type(structure->type);
    if (structure->callable_type) {
        emit_callable_type(output, structure, name);
        return;
    }
    if (structure->native_struct) {
        native_typedef(output, structure, name);
    } else {
        fprintf(output, "typedef struct %s {\n", name);
        if (structure->endpoint_message)
            fputs("    uint64_t token;\n", output);
        else if (!structure->fields)
            fputs("    uint8_t empty;\n", output);
        for (Binding *field = structure->fields; field; field = field->next)
            fprintf(output, "    %s %s;\n", emit_c_type(field->type), emit_c_name("meo_field_", field->name));
        fprintf(output, "} %s;\n", name);
    }
    Type optional = nullable_type(structure->type);
    if (optional)
        fprintf(output, "typedef struct { uint8_t present; %s value; } %s;\n",
                name, emit_c_type(optional));
    if (structure->managed)
        emit_managed_struct(output, structure, name);
    if (optional && structure->managed) {
        const char *nullable = emit_c_type(optional);
        const char *drop = emit_c_struct_helper(optional, "meo_struct_drop_");
        const char *copy = emit_c_struct_helper(optional, "meo_struct_try_copy_");
        fprintf(output, "static void %s(void *slot) {\n"
                        "    %s *value = slot;\n"
                        "    %s(&value->value);\n"
                        "    value->present = 0;\n}\n\n",
                drop, nullable, emit_c_struct_helper(structure->type, "meo_struct_drop_"));
        fprintf(output, "static int %s(%s *destination, const %s *source) {\n"
                        "    %s staged = {0};\n"
                        "    if (source->present && !%s(&staged.value, &source->value)) return 0;\n"
                        "    staged.present = source->present;\n"
                        "    %s(destination);\n"
                        "    *destination = staged;\n"
                        "    return 1;\n}\n\n",
                copy, nullable, nullable, nullable,
                emit_c_struct_helper(structure->type, "meo_struct_try_copy_"), drop);
        fprintf(output, "static %s %s(%s source) {\n"
                        "    %s copy = {0};\n"
                        "    if (!%s(&copy, &source)) meo_string_failure();\n"
                        "    return copy;\n}\n\n",
                nullable, emit_c_struct_helper(optional, "meo_struct_copy_"), nullable, nullable, copy);
        fprintf(output, "static %s %s(%s *slot) {\n"
                        "    %s value = *slot;\n"
                        "    *slot = (%s){0};\n"
                        "    return value;\n}\n\n",
                nullable, emit_c_struct_helper(optional, "meo_struct_take_"), nullable, nullable, nullable);
        if (emit_c_has_callable_weak_references(structure))
            fprintf(output, "static void %s(void *payload, MeoWeakReferenceVisitor visit) {\n"
                            "    %s *value = payload;\n"
                            "    if (value->present) %s(&value->value, visit);\n}\n\n",
                    emit_c_struct_weak_visitor(optional), nullable, emit_c_struct_weak_visitor(structure->type));
    }

    fprintf(output, "static int %s(%s left, %s right) {\n",
            emit_c_symbol("meo_struct_equal_", structure->name), name, name);
    for (Binding *field = structure->fields; field; field = field->next) {
        const char *member = emit_c_field_name(field);
        compare_member(output, field->type, field->list_type,
                       emit_c_format("left.%s", member), emit_c_format("right.%s", member));
    }
    fputs(structure->endpoint_message ? "    return left.token == right.token;\n}\n\n" :
                                       "    return 1;\n}\n\n", output);
    if (meo_context->map_types && map_key_supported(structure->type)) {
        fprintf(output, "static uint64_t %s(%s key, uint64_t seed) {\n",
                emit_c_symbol("meo_struct_hash_", structure->name), name);
        if (structure->endpoint_message)
            fprintf(output, "    seed = %s;\n", emit_c_map_hash_code(TYPE_UINT64, "key.token", "seed"));
        for (Binding *field = structure->fields; field; field = field->next) {
            const char *member = emit_c_format("key.%s", emit_c_field_name(field));
            fprintf(output, "    seed = %s;\n", emit_c_map_hash_code(field->type, member, "seed"));
        }
        fputs("    return seed;\n}\n\n", output);
    }
}

void emit_c_exception_type(FILE *output, StructType *structure) {
    const char *type = emit_c_type(structure->type);
    const char *drop = "NULL";
    if (!strcmp(structure->name.text, "OutOfMemoryException")) {
        fprintf(output, "static void %s(%s value, const char *path, int line) {\n"
                        "    meo_out_of_memory(\"MEO out of memory\\n\");\n}\n\n",
                emit_c_symbol("meo_throw_", structure->name), type);
        return;
    }
    if (structure->managed) {
        drop = emit_c_symbol("meo_exception_drop_", structure->name);
        fprintf(output, "static void %s(void *payload) {\n"
                        "    %s((%s *)payload);\n"
                        "}\n\n",
                drop, emit_c_struct_helper(structure->type, "meo_struct_drop_"), type);
    }
    Binding *debug_message_field = NULL;
    for (Binding *field = structure->fields; field; field = field->next)
        if (field->name && !strcmp(field->name, "v_message") &&
            !strcmp(type_name(field->type), "string")) {
            debug_message_field = field;
            break;
        }
    fprintf(output,
            "static void %s(%s value, const char *path, int line) {\n"
            "    size_t storage_size = meo_throw_storage_size();\n"
            "    MeoThrownException *storage = malloc(storage_size);\n"
            "    MeoExceptionRecord *record = storage ? &storage->record : NULL;\n"
            "    %s *payload = record ? malloc(sizeof(*payload)) : NULL;\n"
            "    if (!record || !payload) {\n"
            "        free(record);\n"
            "        free(payload);\n",
            emit_c_symbol("meo_throw_", structure->name), type, type);
    if (structure->managed)
        fprintf(output, "        %s(&value);\n", emit_c_struct_helper(structure->type, "meo_struct_drop_"));
    fputs("        meo_out_of_memory(\"MEO exception storage failed\\n\");\n"
          "    }\n"
          "    *payload = value;\n"
          "    *record = (MeoExceptionRecord){\n",
          output);
    fprintf(output, "        .type = %u,\n"
                    "        .name = %s,\n"
                    "        .path = path,\n"
                    "        .line = line,\n"
                    "        .payload = payload,\n"
                    "        .drop_payload = %s\n"
                    "    };\n",
            (unsigned)structure->type,
            emit_c_quoted_text(structure->name.text, structure->name.text + strlen(structure->name.text)), drop);
    if (debug_message_field) {
        const char *member = emit_c_name("meo_field_", debug_message_field->name);
        fprintf(output,
                "    record->debug_message = value.%s.bytes;\n"
                "    record->debug_message_length = value.%s.length;\n",
                member, member);
    }
    fputs("    meo_capture_trace(storage, storage_size);\n"
          "    record->trace = &storage->trace;\n"
          "    meo_debug_exception_hook(record, 0);\n"
          "    meo_exception_raise_record(record);\n"
          "}\n\n", output);
}
