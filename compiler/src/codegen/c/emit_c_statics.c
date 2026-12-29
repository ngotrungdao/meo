#include "emit_c_statics.h"
#include <string.h>
#include "emit_c_names.h"
#include "emit_c_literals.h"
#include "emit_c_types.h"
#include "emit_c_values.h"
#include "../../../../runtime/platform/library_runtime.h"

static const char *static_field_name(Binding *field) {
    return emit_c_format("%s_%s", emit_c_symbol("meo_static_", field->declaring_class->name),
                  emit_c_name("", field->name));
}

static const char *static_field_symbol(Binding *field) {
    return emit_c_format("meo_program_statics()->%s", static_field_name(field));
}

const char *emit_c_static_field_getter(Binding *field) {
    return emit_c_format("%s_%s", emit_c_symbol("meo_get_static_", field->declaring_class->name),
                  emit_c_name("", field->name));
}

static const char *static_field_state(Binding *field) {
    return emit_c_format("%s_state", static_field_symbol(field));
}

static const char *static_field_owner(Binding *field) {
    return emit_c_format("%s_owner", static_field_symbol(field));
}

static const char *static_field_storage_type(Binding *field) {
    if (field->type == OBJECT && map_or_set_tag(field->list_type))
        return "MeoValueMap *";
    if (field->type == OBJECT && field->list_type)
        return "MeoEmbeddedList *";
    if (field->type == OBJECT)
        return "MeoObject *";
    return emit_c_type(field->type);
}

void emit_c_static_declarations(EmitCContext *ctx) {
    fputs("typedef struct MeoProgramStatics {\n    uint8_t reserved;\n", ctx->output);
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next) {
        for (Binding *field = class_type->static_fields; field; field = field->next) {
            const char *storage = static_field_storage_type(field);
            const char *name = static_field_name(field);
            fprintf(ctx->output, "    %s %s;\n    uint8_t %s_state;\n", storage, name, name);
            if (field->type == OBJECT || field->type == WEAK || emit_c_managed_value(field->type))
                fprintf(ctx->output, "    MeoOwner %s_owner;\n", name);
        }
    }
    fputs("} MeoProgramStatics;\n"
          "static MeoProgramStatics meo_default_program_statics;\n"
          "static MeoProgramStatics *meo_program_statics(void) {\n"
          "    if (meo_active_runtime == &meo_default_runtime) return &meo_default_program_statics;\n"
          "    if (!meo_active_runtime->program_statics) abort();\n"
          "    return meo_active_runtime->program_statics;\n"
          "}\n", ctx->output);
    for (Class *class_type = meo_context->classes; class_type; class_type = class_type->next)
        for (Binding *field = class_type->static_fields; field; field = field->next)
            fprintf(ctx->output, "static %s *%s(void);\n", static_field_storage_type(field),
                    emit_c_static_field_getter(field));
    fputc('\n', ctx->output);
    fputs(meo_library_runtime, ctx->output);
}

void emit_c_static_initializer(EmitCContext *ctx, Binding *field) {
    /* A lazy getter has no source function. Give its calls an independent
       analysis root and a source location, including constructor arguments. */
    Function *getter = allocate(sizeof(*getter));
    getter->name = field->declaring_class->name;
    getter->type = VOID;
    getter->body = allocate(sizeof(*getter->body));
    getter->body->kind = BLOCK;
    getter->body->token = field->initializer ? field->initializer->token : getter->name;
    getter->body->range = field->initializer ? field->initializer->range : getter->name.range;
    ctx->current_function = getter;
    ctx->current_statement = getter->body;
    ctx->static_initializer = 1;
    ++ctx->atomic_depth;
    const char *storage = static_field_symbol(field);
    const char *state = static_field_state(field);
    const char *owner = static_field_owner(field);
    StructType *cycle = find_struct((Token){NAME, "CircularInitializationException"});
    StructType *failed = find_struct((Token){NAME, "InitializationException"});
    Token origin = getter->body->token;
    const char *path = emit_c_quoted_source_path(origin.path);
    /* Throw before entering a new initialization frame. The active attempt
       owns its state transition, and a failed property is never retried. */
    const char *label = emit_c_format("%s.%s", field->declaring_class->name.text, field->name);
    fprintf(ctx->output, "static %s *%s(void) {\n"
                    "    if (%s == 2) return &%s;\n"
                    "    if (%s == 1) %s((%s){0}, %s, %d);\n"
                    "    if (%s == 3) %s((%s){0}, %s, %d);\n"
                    "    if (meo_static_cleanup_done || meo_finally_depth) {\n"
                    "        fputs(\"MEO static initialization during cleanup: %s.%s\\n\", stderr);\n"
                    "        meo_cleanup_and_exit();\n"
                    "    }\n"
                    "    %s = 1;\n"
                    "    MeoOwner *meo_static_boundary = meo_owners;\n"
                    "    MeoExceptionFrame meo_static_exception;\n"
                    "    meo_exception_frame_push(&meo_static_exception, meo_static_boundary);\n"
                    "    static const MeoTraceFunction meo_function_info = {%s, %s};\n"
                    "    volatile int meo_source_line = %d;\n"
                    "    meo_static_exception.function = &meo_function_info;\n"
                    "    meo_static_exception.line = &meo_source_line;\n"
                    "    if (setjmp(meo_static_exception.target) != 0) {\n"
                    "        %s = 3;\n"
                    "        meo_exception_frame_pop(&meo_static_exception);\n"
                    "        meo_exception_forward();\n"
                    "        abort();\n"
                    "    }\n"
                    "#ifdef MEO_TASKS\n"
                    "    MeoOwner meo_static_guard;\n"
                    "    meo_atomic_enter(&meo_static_guard);\n"
                    "#endif\n",
            static_field_storage_type(field), emit_c_static_field_getter(field),
            state, storage,
            state, emit_c_symbol("meo_throw_", cycle->name), emit_c_type(cycle->type), path, origin.line,
            state, emit_c_symbol("meo_throw_", failed->name), emit_c_type(failed->type), path, origin.line,
            field->declaring_class->name.text, field->name, state,
            emit_c_quoted_text(label, label + strlen(label)), path, origin.line, state);

    if (field->type == OBJECT) {
        Expression *initial = field->initializer;
        if (field->list_type) require_default_constructor(initial->arguments);
        const char *object = emit_c_format("meo_static_object_%u", (unsigned)++ctx->temporary_id);
        fprintf(ctx->output, "    MeoOwner meo_static_staged_owner;\n");
        if (map_or_set_tag(field->list_type)) {
            fprintf(ctx->output, "    MeoValueMap *%s = meo_map_new_owner(&meo_static_staged_owner, &meo_map_type_%d);\n",
                    object, -field->list_type);
        } else if (stored_list(field->list_type)) {
            fprintf(ctx->output, "    MeoEmbeddedList *%s = meo_list_new_stored(&meo_static_staged_owner, %s);\n",
                    object, emit_c_lowering_list_storage_arguments(field->list_type));
        } else if (field->list_type) {
            fprintf(ctx->output, "    MeoEmbeddedList *%s = meo_list_new_owner(&meo_static_staged_owner, &%s_type);\n",
                    object, emit_c_child_symbol(field->class_type, field->list_type));
        } else {
            Class *actual = reference_class(initial->token, initial->list_type);
            fprintf(ctx->output, "    MeoObject *%s = meo_new_owner(&meo_static_staged_owner, &%s_type);\n",
                    object, emit_c_symbol("meo_class_", actual->name));
            emit_c_lowering_class_field_defaults(ctx, actual, emit_c_format("((%s *)%s)",
                                     emit_c_symbol("meo_class_", actual->name), object));
            if (actual->constructor) {
                initial->direct_call = class_constructor(actual, initial->arguments);
                const char *arguments = emit_c_lowering_constructor_arguments(ctx, actual, 0, initial->arguments);
                emit_c_lowering_call_constructor(ctx, initial->direct_call, emit_c_format("(%s *)%s", emit_c_symbol("meo_class_", actual->name), object),
                                 arguments);
            } else {
                require_default_constructor(initial->arguments);
            }
        }
        /* Keep the object guarded while releasing constructor arguments.
           Disarming requires the staged owner at the top of the stack. */
        emit_c_lowering_cleanup_to(ctx, "&meo_static_staged_owner");
        fprintf(ctx->output, "    %s = %s;\n"
                        "    meo_disarm_owner(&meo_static_staged_owner);\n"
                        "    meo_track_static_owner(&%s, (MeoObject *)%s);\n",
                storage, object, owner, object);
    } else {
        if (field->initializer) {
            const char *boundary = emit_c_lowering_cleanup_mark(ctx);
            if (field->type == WEAK) {
                const char *initial = emit_c_lowering_acquire_weak(ctx, field->initializer, field->class_type,
                                                   field->list_type);
                fprintf(ctx->output, "    %s = %s;\n", storage, initial);
            } else {
                Value initial = emit_c_lowering_expect(ctx, field->initializer, field->type);
                fprintf(ctx->output, "    %s = %s;\n", storage,
                        emit_c_lowering_storage_code(initial, field->type, 1));
            }
            emit_c_lowering_cleanup_to(ctx, boundary);
        } else if (emit_c_value_default(field->type)) {
            fprintf(ctx->output, "    %s = %s;\n", storage, emit_c_value_default(field->type));
        }
        /* Register only successful values, after their dependencies. */
        if (field->type == WEAK) {
            fprintf(ctx->output, "    meo_track_static_weak(&%s, &%s);\n", owner, storage);
        } else if (base_value_type(field->type) == TEXT) {
            fprintf(ctx->output, "    meo_track_static_text(&%s, &(%s));\n", owner,
                    emit_c_text_slot(storage, field->type));
        } else if (emit_c_managed_struct(field->type)) {
            fprintf(ctx->output, "    meo_track_static_value(&%s, &%s, %s, %s);\n", owner, storage,
                    emit_c_struct_helper(field->type, "meo_struct_drop_"),
                    emit_c_struct_weak_visitor(field->type));
        }
    }

    fprintf(ctx->output, "    meo_cleanup_to(meo_static_boundary);\n"
                    "    %s = 2;\n"
                    "    meo_exception_frame_pop(&meo_static_exception);\n"
                    "    return &%s;\n"
                    "}\n\n",
            state, storage);
    --ctx->atomic_depth;
    ctx->static_initializer = 0;
    ctx->current_statement = NULL;
    ctx->current_function = NULL;
}

