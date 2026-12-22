#include "compiler_internal.h"
#include "compiler.h"
#include "emit_c_runtime.h"
#include "runtime.h"
#include "object_runtime.h"
#include "embedded_runtime.h"
#include "process_runtime.h"
#include "string_runtime.h"
#include "numeric_parse_runtime.h"
#include "unicode_case_data.h"
#include "unicode_case_runtime.h"
#include "map_runtime.h"

void emit_c_runtime_prefix(FILE *output, int unicode_case) {
    StructType *oom = find_struct((Token){NAME, "OutOfMemoryException"});
    fprintf(output, "#define VO4_OOM_TYPE %u\n", (unsigned)oom->type);
    fputs(vo4_runtime_headers, output);
    if (vo4_disabled_features & VO4_DISABLE_PROCESS_CHILDREN)
        fputs("#define VO4_NO_CHILDREN 1\n", output);
    for (Module *m = first_module(); m; m = m->next) {
        if (!m->native_used) continue;
        if (m->native_source)
            fprintf(output, "%s\n", m->native_source);
        else if (m->native_include)
            fprintf(output, "#include <%s>\n", m->native_include);
    }
    fputs(vo4_object_runtime, output);
    fputs(vo4_string_runtime, output);
    fputs(vo4_numeric_parse_runtime, output);
    if (unicode_case) {
        for (size_t i = 0; i < sizeof vo4_unicode_case_data / sizeof vo4_unicode_case_data[0]; ++i)
            fputs(vo4_unicode_case_data[i], output);
        fputs(vo4_unicode_case_runtime, output);
    }
}

void emit_c_runtime_after_types(FILE *output) {
    fputs("#ifdef VO4_RUNTIME_VALIDATE\n"
          "static void vo_visit_collection_values(VoObject *, VoWeakReferenceVisitor);\n"
          "#endif\n", output);
    fputs(vo4_embedded_runtime, output);
    fputs(vo4_runtime, output);
    fputs(vo4_host_startup, output);
    if (map_types)
        fputs(vo4_map_runtime, output);
}
