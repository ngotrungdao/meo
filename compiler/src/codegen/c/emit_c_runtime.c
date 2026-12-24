#include "core/compiler_internal.h"
#include "compiler.h"
#include "emit_c_runtime.h"
#include "emit_c_lowering.h"
#include "../../../../runtime/exceptions/runtime.h"
#include "../../../../runtime/memory/object_runtime.h"
#include "../../../../runtime/collections/embedded_runtime.h"
#include "../../../../runtime/platform/process_runtime.h"
#include "../../../../runtime/memory/string_runtime.h"
#include "../../../../runtime/memory/string_sink_runtime.h"
#include "../../../../runtime/collections/map_runtime.h"

void emit_c_runtime_prefix(FILE *output, const char *late_source, unsigned features) {
    StructType *oom = find_struct((Token){NAME, "OutOfMemoryException"});
    fprintf(output, "#define VO4_OOM_TYPE %u\n", (unsigned)oom->type);
    fputs(vo4_runtime_headers, output);
    int needs_sink = 0, declares_sink = 0;
    for (Function *f = vo4_context->functions; f; f = f->next) {
        if (!string_sink_result(f)) continue;
        if (f->reachable) needs_sink = 1;
        /* An inline source may also define unused functions in a live file. */
        if (source_external(f) && token_module(f->name)->native_used) declares_sink = 1;
    }
    if (needs_sink || declares_sink || late_source) fputs(vo4_sink_declaration, output);
    fputs("#ifndef VO4_UTF8_VIEW_DEFINED\n#define VO4_UTF8_VIEW_DEFINED\n"
          "struct vo4_utf8_view { const char *bytes; size_t length; };\n#endif\n", output);
    if (vo4_context->disabled_features & VO4_DISABLE_PROCESS_CHILDREN)
        fputs("#define VO4_NO_CHILDREN 1\n", output);
    for (Module *m = first_module(); m; m = m->next) {
        if (!m->native_used) continue;
        if (m->native_source)
            fprintf(output, "%s\n", m->native_source);
    }
    fputs(vo4_object_runtime, output);
    fputs(vo4_string_runtime, output);
    if (needs_sink) fputs(vo4_sink_runtime, output);
    if (features & USE_STRING_LIST_VIEW)
        fputs("#define VO4_STRING_LIST_VIEW 1\n"
              "static VO4_RUNTIME_THREAD_LOCAL struct VoEmbeddedList *vo_string_list_source;\n"
              "static size_t vo_string_list_count(uint64_t);\n"
              "static struct vo4_utf8_view vo_string_list_at(uint64_t, size_t);\n", output);
    if (late_source) {
        fputs("static struct vo4_utf8_view vo_string_span(VoString text) {\n"
              "    return (struct vo4_utf8_view){text.bytes, text.length};\n"
              "}\n", output);
        fprintf(output, "%s\n", late_source);
    }

}

void emit_c_runtime_after_types(FILE *output, unsigned features) {
    fputs("#ifdef VO4_RUNTIME_VALIDATE\n"
          "static void vo_visit_collection_values(VoObject *, VoWeakReferenceVisitor);\n"
          "#endif\n", output);
    fputs(vo4_embedded_runtime, output);
    if (features & USE_STRING_LIST_VIEW) fputs(vo4_string_list_view, output);
    if (features & USE_NATIVE_CONVERSION) {
        fputs(native_conversion_policy, output);
        fputs(vo4_native_conversions, output);
    }
    fputs(vo4_runtime, output);
    fputs(vo4_host_startup, output);
    if (vo4_context->map_types)
        fputs(vo4_map_runtime, output);
}
