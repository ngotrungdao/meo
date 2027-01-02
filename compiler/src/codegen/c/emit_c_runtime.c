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

void emit_c_runtime_prefix(FILE *output, const char *late_source, unsigned features, int source_headers) {
    StructType *oom = find_struct((Token){NAME, "OutOfMemoryException"});
    fprintf(output, "#define MEO_OOM_TYPE %u\n", (unsigned)oom->type);
    fputs(meo_runtime_headers, output);
    int needs_sink = 0, declares_sink = 0;
    for (Function *f = meo_context->functions; f; f = f->next) {
        if (!string_sink_result(f)) continue;
        if (f->reachable) needs_sink = 1;
        /* An inline source may also define unused functions in a live file. */
        if (source_external(f) && token_module(f->name)->native_used) declares_sink = 1;
    }
    if (needs_sink || declares_sink || late_source) fputs(meo_sink_declaration, output);
    fputs("#ifndef MEO_UTF8_VIEW_DEFINED\n#define MEO_UTF8_VIEW_DEFINED\n"
          "struct meo_utf8_view { const char *bytes; size_t length; };\n#endif\n", output);
    if (source_headers)
        fputs("/* MEO_NATIVE_HEADER_INCLUDES */\n#ifndef MEO_NATIVE_HEADERS_INCLUDED\n"
              "#error C struct headers must be supplied by the Meo driver\n#endif\n", output);
    if (meo_context->disabled_features & MEO_DISABLE_PROCESS_CHILDREN)
        fputs("#define MEO_NO_CHILDREN 1\n", output);
    for (Module *m = first_module(); m; m = m->next) {
        if (!m->native_used) continue;
        if (m->native_source)
            fprintf(output, "%s\n", m->native_source);
    }
    fputs(meo_object_runtime, output);
    fputs(meo_string_runtime, output);
    if (needs_sink) fputs(meo_sink_runtime, output);
    if (features & USE_STRING_LIST_VIEW)
        fputs("#define MEO_STRING_LIST_VIEW 1\n"
              "static MEO_RUNTIME_THREAD_LOCAL struct MeoEmbeddedList *meo_string_list_source;\n"
              "static size_t meo_string_list_count(uint64_t);\n"
              "static struct meo_utf8_view meo_string_list_at(uint64_t, size_t);\n", output);
    if (late_source) {
        fputs("static struct meo_utf8_view meo_string_span(MeoString text) {\n"
              "    return (struct meo_utf8_view){text.bytes, text.length};\n"
              "}\n", output);
        fprintf(output, "%s\n", late_source);
    }

}

void emit_c_runtime_after_types(FILE *output, unsigned features) {
    fputs("#ifdef MEO_RUNTIME_VALIDATE\n"
          "static void meo_visit_collection_values(MeoObject *, MeoWeakReferenceVisitor);\n"
          "#endif\n", output);
    fputs(meo_embedded_runtime, output);
    if (features & USE_STRING_LIST_VIEW) fputs(meo_string_list_view, output);
    if (features & USE_NATIVE_CONVERSION) {
        fputs(native_conversion_policy, output);
        fputs(meo_native_conversions, output);
    }
    fputs(meo_runtime, output);
    fputs(meo_bits, output);
    fputs(meo_host_startup, output);
    if (meo_context->map_types)
        fputs(meo_map_runtime, output);
}
