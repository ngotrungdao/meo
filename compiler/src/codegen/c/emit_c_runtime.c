#include "compiler_internal.h"
#include "emit_c_runtime.h"
#include "runtime.h"
#include "object_runtime.h"
#include "embedded_runtime.h"
#include "file_runtime.h"
#include "console_runtime.h"
#include "process_runtime.h"
#include "process_stream_runtime.h"
#include "process_linux_runtime.h"
#include "string_runtime.h"
#include "numeric_parse_runtime.h"
#include "unicode_case_data.h"
#include "unicode_case_runtime.h"
#include "map_runtime.h"

void emit_c_runtime_prefix(FILE *output) {
    StructType *oom = find_struct((Token){NAME, "OutOfMemoryException"});
    fprintf(output, "#define VO4_OOM_TYPE %u\n", (unsigned)oom->type);
    fputs(vo4_object_runtime, output);
    fputs(vo4_string_runtime, output);
    fputs(vo4_numeric_parse_runtime, output);
    for (size_t i = 0; i < sizeof vo4_unicode_case_data / sizeof vo4_unicode_case_data[0]; ++i)
        fputs(vo4_unicode_case_data[i], output);
    fputs(vo4_unicode_case_runtime, output);
}

int emit_c_uses_process(void) {
    for (Function *function = functions; function; function = function->next)
        if (function->basic_primitive && !is_console_primitive(function->basic_primitive))
            return 1;
    return 0;
}

void emit_c_runtime_after_types(FILE *output, int process_children) {
    fputs("#ifdef VO4_RUNTIME_VALIDATE\n"
          "static void vo_visit_collection_values(VoObject *, VoWeakReferenceVisitor);\n"
          "#endif\n", output);
    fputs(vo4_embedded_runtime, output);
    fputs(vo4_runtime, output);
    for (Function *function = functions; function; function = function->next)
        if (function->builtin_file) {
            fputs(vo4_file_runtime, output);
            break;
        }
    for (Function *function = functions; function; function = function->next)
        if (is_console_primitive(function->basic_primitive)) {
            fputs(vo4_console_runtime, output);
            break;
        }
    if (emit_c_uses_process() || process_children)
        fputs(vo4_process_runtime, output);
    if (process_children) {
        fputs(vo4_process_child_runtime, output);
        fputs(vo4_process_stream_runtime, output);
        fputs(vo4_process_linux_runtime, output);
    }
    if (map_types)
        fputs(vo4_map_runtime, output);
}
