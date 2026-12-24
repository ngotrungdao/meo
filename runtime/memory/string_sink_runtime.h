#ifndef VO4_STRING_SINK_RUNTIME_H
#define VO4_STRING_SINK_RUNTIME_H

#define VO4_EMBED_SINK_DECLARATION
#include "vo4_string_sink.h"
#undef VO4_EMBED_SINK_DECLARATION

/* Embed the same declaration exposed to separately compiled C providers. */
#define VO4_SINK_STRINGIFY_(x) #x
#define VO4_SINK_STRINGIFY(x) VO4_SINK_STRINGIFY_(x)
static const char vo4_sink_declaration[] =
    "#ifndef VO4_STRING_SINK_H\n#define VO4_STRING_SINK_H\n"
    VO4_SINK_STRINGIFY(VO4_STRING_SINK_DECLARATION) ";\n#endif\n";
#undef VO4_SINK_STRINGIFY
#undef VO4_SINK_STRINGIFY_
#undef VO4_STRING_SINK_DECLARATION

static const char vo4_sink_runtime[] =
    "typedef struct { VoString *out, *work; int failed; } VoSinkState;\n"
    "static int vo_sink_reserve(void *context, size_t total) {\n"
    "    VoSinkState *s = context;\n"
    "    if (s->failed) return 0;\n"
    "    if (!total || total < s->out->capacity) return 1;\n"
    "    VoString next;\n"
    "    if (!vo_string_try_init(&next, total)) { s->failed = 1; return 0; }\n"
    "    if (s->out->length) memcpy((char *)next.bytes, s->out->bytes, s->out->length);\n"
    "    next.length = s->out->length;\n"
    "    ((char *)next.bytes)[next.length] = 0;\n"
    "    vo_string_release(s->out);\n"
    "    *s->out = next;\n"
    "    return 1;\n"
    "}\n"
    "static int vo_sink_append(void *context, const char *bytes, size_t n) {\n"
    "    VoSinkState *s = context;\n"
    "    if (s->failed) return 0;\n"
    "    if (n && !bytes) { s->failed = 2; return 0; }\n"
    "    if (!vo_string_try_append(s->out, vo_string_view(bytes, n))) { s->failed = 1; return 0; }\n"
    "    return 1;\n"
    "}\n"
    "static void *vo_sink_scratch(void *context, size_t count, size_t width) {\n"
    "    VoSinkState *s = context;\n"
    "    if (s->failed) return NULL;\n"
    "    if (width && count > SIZE_MAX / width) { s->failed = 1; return NULL; }\n"
    "    size_t n = count * width;\n"
    "    if (n >= s->work->capacity) {\n"
    "        vo_string_release(s->work);\n"
    "        if (!vo_string_try_init(s->work, n)) { s->failed = 1; return NULL; }\n"
    "    }\n"
    "    return (void *)s->work->bytes;\n"
    "}\n"
    "static struct vo4_string_sink vo_sink_open(VoSinkState *s) {\n"
    "    return (struct vo4_string_sink){s, vo_sink_reserve, vo_sink_append, vo_sink_scratch};\n"
    "}\n"
    "static void vo_sink_finish_from(VoSinkState *s, size_t start) {\n"
    "    size_t bad;\n"
    "    if (s->failed == 1) vo_string_failure();\n"
    "    if (s->failed || start > s->out->length ||\n"
    "        (start < s->out->length && !vo_string_valid_utf8(\n"
    "            vo_string_view(s->out->bytes + start, s->out->length - start), &bad))) {\n"
    "        fputs(\"VO4 invalid native UTF-8 string result\\n\", stderr);\n"
    "        vo_cleanup_and_exit();\n"
    "    }\n"
    "}\n"
    "static void vo_sink_finish(VoSinkState *s) { vo_sink_finish_from(s, 0); }\n"
    /* The first member remains the ABI context for reserve and scratch.
       Advance the validation boundary only for complete, immutable input
       forwarded at that boundary. A partial or foreign write needs a scan. */
    "typedef struct { VoSinkState base; VoString input; size_t checked; } VoInputSink;\n"
    "static int vo_sink_forward(void *context, const char *bytes, size_t n) {\n"
    "    VoInputSink *s = context;\n"
    "    size_t before = s->base.out->length;\n"
    "    if (!vo_sink_append(&s->base, bytes, n)) return 0;\n"
    "    if (before == s->checked && bytes == s->input.bytes && n == s->input.length)\n"
    "        s->checked = s->base.out->length;\n"
    "    return 1;\n"
    "}\n"
    /* Register scratch before entry. An empty top slot has nothing to release.
       Use normal unwinding on failure or if the native call acquired storage. */
    "#define VO4_SINK_CALL(output, invoke) VO4_SCOPED_CALL(output, (VoString){0}, vo_sink_append, invoke)\n"
    "#define VO4_INPUT_CALL(output, value, invoke) VO4_SCOPED_CALL(output, value, vo_sink_forward, invoke)\n"
    "#define VO4_SCOPED_CALL(output, input_value, write_fn, invoke) do { \\\n"
    "    VoOwner *vo_boundary = vo_owners, vo_owner; \\\n"
    "    VoString vo_work = {0}; \\\n"
    "    vo_track_text(&vo_owner, &vo_work); \\\n"
    "    VoInputSink vo_call = {{(output), &vo_work, 0}, (input_value), (output)->length}; \\\n"
    "    const struct vo4_string_sink vo_sink = {&vo_call.base, vo_sink_reserve, write_fn, vo_sink_scratch}; \\\n"
    "    invoke; \\\n"
    "    vo_sink_finish_from(&vo_call.base, vo_call.checked); \\\n"
    "    if (vo_owners == &vo_owner && !vo_work.bytes) vo_owners = vo_boundary; \\\n"
    "    else vo_cleanup_to(vo_boundary); \\\n"
    "} while (0)\n";

#endif
