#include "../codegen/c/emit_c_lowering.h"
#include "../codegen/c/emit_c_names.h"

/* The semantic graph is sealed. Generated adapters can still introduce
   direct operations, but must never append calls to the analyzed body. */
void emit_c_note_suspension(EmitCContext *ctx, const char *operation) {
    require_effect_region(operation, ctx->finally_depth, ctx->atomic_depth, ctx->static_initializer);
}

void emit_c_note_native(EmitCContext *ctx, Function *function) {
    emit_c_reference(ctx, function);
    if (native_requires_atomic_safe(function) && ctx->atomic_depth)
        require_effect_region(emit_c_format("native call '%s' without atomic_safe", function->name.text),
                              0, ctx->atomic_depth, ctx->static_initializer);
}

void emit_c_note_task(EmitCContext *ctx, Function *body) {
    emit_c_reference(ctx, body);
    if (body->isolate_body)
        require_effect_region("isolate creation", 0, ctx->atomic_depth, ctx->static_initializer);
}
