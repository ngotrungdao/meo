#include "compiler_internal.h"
#include "compiler.h"
#include "emit_c_runtime.h"
#include "emit_c_lowering.h"
#include "runtime.h"
#include "object_runtime.h"
#include "embedded_runtime.h"
#include "process_runtime.h"
#include "string_runtime.h"
#include "map_runtime.h"

void emit_c_runtime_prefix(FILE *output, const char *text_source, const char *case_source) {
    StructType *oom = find_struct((Token){NAME, "OutOfMemoryException"});
    fprintf(output, "#define VO4_OOM_TYPE %u\n", (unsigned)oom->type);
    fputs(vo4_runtime_headers, output);
    if (vo4_disabled_features & VO4_DISABLE_PROCESS_CHILDREN)
        fputs("#define VO4_NO_CHILDREN 1\n", output);
    for (Module *m = first_module(); m; m = m->next) {
        if (!m->native_used) continue;
        if (m->native_source)
            fprintf(output, "%s\n", m->native_source);
    }
    fputs(vo4_object_runtime, output);
    fputs(vo4_string_runtime, output);
    if (text_source) {
        fprintf(output, "%s\n", text_source);
        fputs("static VoTextSpan vo_text_span(VoString text) {\n"
              "    return (VoTextSpan){text.bytes, text.length};\n"
              "}\n"
              "\n"
              "static int vo_text_valid(VoTextSpan text) {\n"
              "    size_t bad;\n"
              "    return vo_string_valid_utf8(vo_string_view(text.bytes, text.length), &bad);\n"
              "}\n"
              "static VoTextSpan vo_text_item(const void *items, size_t i) {\n"
              "    return vo_text_span(((const VoString *)items)[i]);\n"
              "}\n"
              "static size_t vo_text_decode(const char *bytes, uint32_t *scalar) {\n"
              "    return vo_string_decode(bytes, scalar);\n"
              "}\n"
              "\n"
              "static void vo_text_fail(const char *message) {\n"
              "    if (!message) vo_string_failure();\n"
              "    fputs(message, stderr);\n"
              "    vo_cleanup_and_exit();\n"
              "}\n"
              "\n"
              "static void vo_text_reserve(void *slot, size_t length) {\n"
              "    if (!vo_string_try_init(slot, length)) vo_string_failure();\n"
              "}\n"
              "\n"
              "static VoTextSpan vo_text_append(void *slot, VoTextSpan part) {\n"
              "    vo_string_append(slot, vo_string_view(part.bytes, part.length));\n"
              "    return vo_text_span(*(VoString *)slot);\n"
              "}\n", output);
    }
    if (case_source) {
        fputs("static void vo_text_append_scalar(void *slot, uint32_t scalar) {\n"
              "    vo_string_append_char4(slot, scalar);\n"
              "}\n", output);
        fputs("static uint32_t *vo_text_workspace(void *slot, size_t count) {\n"
              "    if (count > SIZE_MAX / sizeof(uint32_t)) vo_text_fail(NULL);\n"
              "    vo_text_reserve(slot, count * sizeof(uint32_t));\n"
              "    return (uint32_t *)((VoString *)slot)->bytes;\n"
              "}\n", output);
        fprintf(output, "%s\n", case_source);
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
