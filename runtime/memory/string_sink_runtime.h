#ifndef MEO_STRING_SINK_RUNTIME_H
#define MEO_STRING_SINK_RUNTIME_H

#define MEO_EMBED_SINK_DECLARATION
#include "meo_string_sink.h"
#undef MEO_EMBED_SINK_DECLARATION

/* Embed the same declaration exposed to separately compiled C providers. */
#define MEO_SINK_STRINGIFY_(x) #x
#define MEO_SINK_STRINGIFY(x) MEO_SINK_STRINGIFY_(x)
static const char meo_sink_declaration[] =
    "#ifndef MEO_STRING_SINK_H\n#define MEO_STRING_SINK_H\n"
    MEO_SINK_STRINGIFY(MEO_STRING_SINK_DECLARATION) ";\n#endif\n";
#undef MEO_SINK_STRINGIFY
#undef MEO_SINK_STRINGIFY_
#undef MEO_STRING_SINK_DECLARATION

static const char meo_sink_runtime[] =
    "typedef struct { MeoString *out, *work; int failed; } MeoSinkState;\n"
    "static int meo_sink_reserve(void *context, size_t total) {\n"
    "    MeoSinkState *s = context;\n"
    "    if (s->failed) return 0;\n"
    "    if (!total || total < s->out->capacity) return 1;\n"
    "    MeoString next;\n"
    "    if (!meo_string_try_init(&next, total)) { s->failed = 1; return 0; }\n"
    "    if (s->out->length) memcpy((char *)next.bytes, s->out->bytes, s->out->length);\n"
    "    next.length = s->out->length;\n"
    "    ((char *)next.bytes)[next.length] = 0;\n"
    "    meo_string_release(s->out);\n"
    "    *s->out = next;\n"
    "    return 1;\n"
    "}\n"
    "static int meo_sink_append(void *context, const char *bytes, size_t n) {\n"
    "    MeoSinkState *s = context;\n"
    "    if (s->failed) return 0;\n"
    "    if (n && !bytes) { s->failed = 2; return 0; }\n"
    "    if (!meo_string_try_append(s->out, meo_string_view(bytes, n))) { s->failed = 1; return 0; }\n"
    "    return 1;\n"
    "}\n"
    "static void *meo_sink_scratch(void *context, size_t count, size_t width) {\n"
    "    MeoSinkState *s = context;\n"
    "    if (s->failed) return NULL;\n"
    "    if (width && count > SIZE_MAX / width) { s->failed = 1; return NULL; }\n"
    "    size_t n = count * width;\n"
    "    if (n >= s->work->capacity) {\n"
    "        meo_string_release(s->work);\n"
    "        if (!meo_string_try_init(s->work, n)) { s->failed = 1; return NULL; }\n"
    "    }\n"
    "    return (void *)s->work->bytes;\n"
    "}\n"
    "static struct meo_string_sink meo_sink_open(MeoSinkState *s) {\n"
    "    return (struct meo_string_sink){s, meo_sink_reserve, meo_sink_append, meo_sink_scratch};\n"
    "}\n"
    "static void meo_sink_finish_from(MeoSinkState *s, size_t start) {\n"
    "    size_t bad;\n"
    "    if (s->failed == 1) meo_string_failure();\n"
    "    if (s->failed || start > s->out->length ||\n"
    "        (start < s->out->length && !meo_string_valid_utf8(\n"
    "            meo_string_view(s->out->bytes + start, s->out->length - start), &bad))) {\n"
    "        fputs(\"MEO invalid native UTF-8 string result\\n\", stderr);\n"
    "        meo_cleanup_and_exit();\n"
    "    }\n"
    "}\n"
    "static void meo_sink_finish(MeoSinkState *s) { meo_sink_finish_from(s, 0); }\n"
    /* The first member remains the ABI context for reserve and scratch.
       Advance the validation boundary only for complete, immutable input
       forwarded at that boundary. A partial or foreign write needs a scan. */
    "typedef struct { MeoSinkState base; MeoString input; size_t checked; } MeoInputSink;\n"
    "static int meo_sink_forward(void *context, const char *bytes, size_t n) {\n"
    "    MeoInputSink *s = context;\n"
    "    size_t before = s->base.out->length;\n"
    "    if (!meo_sink_append(&s->base, bytes, n)) return 0;\n"
    "    if (before == s->checked && bytes == s->input.bytes && n == s->input.length)\n"
    "        s->checked = s->base.out->length;\n"
    "    return 1;\n"
    "}\n"
    /* Register scratch before entry. An empty top slot has nothing to release.
       Use normal unwinding on failure or if the native call acquired storage. */
    "#define MEO_SINK_CALL(output, invoke) MEO_SCOPED_CALL(output, (MeoString){0}, meo_sink_append, invoke)\n"
    "#define MEO_INPUT_CALL(output, value, invoke) MEO_SCOPED_CALL(output, value, meo_sink_forward, invoke)\n"
    "#define MEO_SCOPED_CALL(output, input_value, write_fn, invoke) do { \\\n"
    "    MeoOwner *meo_boundary = meo_owners, meo_owner; \\\n"
    "    MeoString meo_work = {0}; \\\n"
    "    meo_track_text(&meo_owner, &meo_work); \\\n"
    "    MeoInputSink meo_call = {{(output), &meo_work, 0}, (input_value), (output)->length}; \\\n"
    "    const struct meo_string_sink meo_sink = {&meo_call.base, meo_sink_reserve, write_fn, meo_sink_scratch}; \\\n"
    "    invoke; \\\n"
    "    meo_sink_finish_from(&meo_call.base, meo_call.checked); \\\n"
    "    if (meo_owners == &meo_owner && !meo_work.bytes) meo_owners = meo_boundary; \\\n"
    "    else meo_cleanup_to(meo_boundary); \\\n"
    "} while (0)\n";

#endif
