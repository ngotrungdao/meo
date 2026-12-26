#include "debug_map.h"
#include <stdlib.h>
#include <string.h>

char *meo_debug_map_duplicate(const char *text) {
    if (!text)
        return NULL;
    size_t length = strlen(text);
    char *copy = malloc(length + 1);
    if (copy)
        memcpy(copy, text, length + 1);
    return copy;
}

int meo_debug_map_append(void **items, size_t *count, size_t *capacity,
                         size_t item_size, const void *item) {
    if (*count == *capacity) {
        size_t next = *capacity ? *capacity * 2 : 8;
        if (next < *capacity || next > SIZE_MAX / item_size)
            return 0;
        void *grown = realloc(*items, next * item_size);
        if (!grown)
            return 0;
        *items = grown;
        *capacity = next;
    }
    memcpy((unsigned char *)*items + *count * item_size, item, item_size);
    ++*count;
    return 1;
}

void meo_debug_map_release_function(MeoDebugFunction *function) {
    if (!function)
        return;
    free((void *)function->name);
    free((void *)function->qualified_name);
    free((void *)function->c_symbol);
    free((void *)function->generic_origin);
    char **arguments = (char **)(uintptr_t)function->generic_arguments;
    for (size_t i = 0; i < function->generic_argument_count; ++i)
        free(arguments ? arguments[i] : NULL);
    free(arguments);
    memset(function, 0, sizeof(*function));
}

void meo_debug_map_release_local(MeoDebugLocal *local) {
    if (!local)
        return;
    free((void *)local->name);
    free((void *)local->c_name);
    free((void *)local->type);
    for (size_t i = 0; i < local->field_count; ++i) {
        free((void *)local->fields[i].name);
        free((void *)local->fields[i].c_name);
        free((void *)local->fields[i].type);
    }
    free((void *)local->fields);
    memset(local, 0, sizeof(*local));
}

MeoDebugMap *meo_debug_map_create(void) {
    return calloc(1, sizeof(MeoDebugMap));
}

void meo_debug_map_destroy(MeoDebugMap *map) {
    if (!map)
        return;
    free(map->compiler_name);
    free(map->compiler_version);
    free(map->source_root);
    free(map->source_root_convention);
    for (size_t i = 0; i < map->source_count; ++i) {
        free((void *)map->sources[i].path);
        free((void *)map->sources[i].encoding);
    }
    for (size_t i = 0; i < map->function_count; ++i)
        meo_debug_map_release_function(&map->functions[i]);
    for (size_t i = 0; i < map->local_count; ++i)
        meo_debug_map_release_local(&map->locals[i]);
    free(map->stamps);
    free(map->sources);
    free(map->functions);
    free(map->statements);
    free(map->locals);
    free(map->handlers);
    for (size_t i = 0; i < map->throw_site_count; ++i) {
        free((void *)map->throw_sites[i].exception_type);
        free((void *)map->throw_sites[i].literal_message);
        for (size_t j = 0; j < map->throw_sites[i].field_count; ++j) {
            free((void *)map->throw_sites[i].fields[j].name);
            free((void *)map->throw_sites[i].fields[j].c_name);
            free((void *)map->throw_sites[i].fields[j].type);
        }
        free((void *)map->throw_sites[i].fields);
    }
    free(map->throw_sites);
    free(map);
}

int meo_debug_map_set_compiler(MeoDebugMap *map, const char *name, const char *version,
                               uint64_t stdlib_revision) {
    if (!map || !name || !*name || !version || !*version)
        return 0;
    char *name_copy = meo_debug_map_duplicate(name);
    char *version_copy = meo_debug_map_duplicate(version);
    if (!name_copy || !version_copy) {
        free(name_copy);
        free(version_copy);
        return 0;
    }
    free(map->compiler_name);
    free(map->compiler_version);
    map->compiler_name = name_copy;
    map->compiler_version = version_copy;
    map->stdlib_revision = stdlib_revision;
    return 1;
}

int meo_debug_map_set_source_root(MeoDebugMap *map, const char *path, const char *convention) {
    if (!map || !path || !*path || !convention || !*convention)
        return 0;
    char *path_copy = meo_debug_map_duplicate(path);
    char *convention_copy = meo_debug_map_duplicate(convention);
    if (!path_copy || !convention_copy) {
        free(path_copy);
        free(convention_copy);
        return 0;
    }
    free(map->source_root);
    free(map->source_root_convention);
    map->source_root = path_copy;
    map->source_root_convention = convention_copy;
    return 1;
}

uint32_t meo_debug_map_add_source(MeoDebugMap *map, const char *path, const char *encoding) {
    if (!map || !path || !*path || !encoding || !*encoding ||
        map->source_count >= (size_t)UINT32_MAX)
        return MEO_DEBUG_MAP_NO_ID;
    char *path_copy = meo_debug_map_duplicate(path);
    char *encoding_copy = meo_debug_map_duplicate(encoding);
    if (!path_copy || !encoding_copy) {
        free(path_copy);
        free(encoding_copy);
        return MEO_DEBUG_MAP_NO_ID;
    }
    MeoDebugSource source = {path_copy, encoding_copy};
    if (!meo_debug_map_append((void **)&map->sources, &map->source_count,
                              &map->source_capacity, sizeof(source), &source)) {
        free(path_copy);
        free(encoding_copy);
        return MEO_DEBUG_MAP_NO_ID;
    }
    return (uint32_t)(map->source_count - 1);
}

uint32_t meo_debug_map_add_function(MeoDebugMap *map, const MeoDebugFunction *input) {
    if (!map || !input || input->source_id >= map->source_count ||
        !input->name || !*input->name || !input->qualified_name || !*input->qualified_name ||
        !input->c_symbol || !*input->c_symbol || input->begin > input->end ||
        ((input->generic_origin || input->specialization_id ||
          input->generic_argument_count) &&
         (!input->generic_origin || !*input->generic_origin)) ||
        input->generic_argument_count > SIZE_MAX / sizeof(char *) ||
        input->generic_argument_count >= (size_t)UINT32_MAX ||
        (input->generic_argument_count && !input->generic_arguments) ||
        map->function_count >= (size_t)UINT32_MAX)
        return MEO_DEBUG_MAP_NO_ID;
    MeoDebugFunction function = {0};
    function.source_id = input->source_id;
    function.begin = input->begin;
    function.end = input->end;
    function.synthetic = !!input->synthetic;
    function.specialization_id = input->specialization_id;
    function.name = meo_debug_map_duplicate(input->name);
    function.qualified_name = meo_debug_map_duplicate(input->qualified_name);
    function.c_symbol = meo_debug_map_duplicate(input->c_symbol);
    function.generic_origin = meo_debug_map_duplicate(input->generic_origin);
    if (!function.name || !function.qualified_name || !function.c_symbol ||
        (input->generic_origin && !function.generic_origin))
        goto fail;
    if (input->generic_argument_count) {
        char **arguments = calloc(input->generic_argument_count, sizeof(*arguments));
        if (!arguments)
            goto fail;
        function.generic_arguments = (const char *const *)(uintptr_t)arguments;
        function.generic_argument_count = input->generic_argument_count;
        for (size_t i = 0; i < input->generic_argument_count; ++i) {
            if (!input->generic_arguments[i] ||
                !(arguments[i] = meo_debug_map_duplicate(input->generic_arguments[i])))
                goto fail;
        }
    }
    if (!meo_debug_map_append((void **)&map->functions, &map->function_count,
                              &map->function_capacity, sizeof(function), &function))
        goto fail;
    return (uint32_t)(map->function_count - 1);
fail:
    meo_debug_map_release_function(&function);
    return MEO_DEBUG_MAP_NO_ID;
}

uint32_t meo_debug_map_add_statement(MeoDebugMap *map, const MeoDebugStatement *input) {
    if (!map || !input || input->function_id >= map->function_count ||
        input->source_id >= map->source_count || input->begin > input->end ||
        (input->has_generated &&
         (!input->generated_begin_line || input->generated_end_line < input->generated_begin_line)) ||
        map->statement_count >= (size_t)UINT32_MAX)
        return MEO_DEBUG_MAP_NO_ID;
    MeoDebugStatement statement = *input;
    statement.synthetic = !!input->synthetic;
    statement.has_generated = !!input->has_generated;
    if (!statement.has_generated)
        statement.generated_begin_line = statement.generated_end_line = 0;
    if (!meo_debug_map_append((void **)&map->statements, &map->statement_count,
                              &map->statement_capacity, sizeof(statement), &statement))
        return MEO_DEBUG_MAP_NO_ID;
    return (uint32_t)(map->statement_count - 1);
}

uint32_t meo_debug_map_add_local(MeoDebugMap *map, const MeoDebugLocal *input) {
    if (!map || !input || input->function_id >= map->function_count ||
        input->source_id >= map->source_count || !input->name || !*input->name ||
        !input->c_name || !*input->c_name || !input->type || !*input->type ||
        input->ownership > MEO_DEBUG_OWNERSHIP_UNKNOWN ||
        (input->has_scope && input->scope_begin > input->scope_end) ||
        (input->field_count && !input->fields) ||
        input->field_count > SIZE_MAX / sizeof(MeoDebugField) ||
        map->local_count >= (size_t)UINT32_MAX)
        return MEO_DEBUG_MAP_NO_ID;
    MeoDebugLocal local = *input;
    local.field_count = 0;
    local.fields = NULL;
    local.name = meo_debug_map_duplicate(input->name);
    local.c_name = meo_debug_map_duplicate(input->c_name);
    local.type = meo_debug_map_duplicate(input->type);
    if (!local.name || !local.c_name || !local.type) {
    meo_debug_map_release_local(&local);
        return MEO_DEBUG_MAP_NO_ID;
    }
    if (input->field_count) {
        MeoDebugField *fields = calloc(input->field_count, sizeof(*fields));
        if (!fields)
            goto fail_fields;
        local.fields = fields;
        local.field_count = input->field_count;
        for (size_t i = 0; i < input->field_count; ++i) {
            const MeoDebugField *source = &input->fields[i];
            if (!source->name || !source->c_name || !source->type ||
                source->ownership > MEO_DEBUG_OWNERSHIP_UNKNOWN)
                goto fail_fields;
            fields[i].name = meo_debug_map_duplicate(source->name);
            fields[i].c_name = meo_debug_map_duplicate(source->c_name);
            fields[i].type = meo_debug_map_duplicate(source->type);
            fields[i].ownership = source->ownership;
            if (!fields[i].name || !fields[i].c_name || !fields[i].type)
                goto fail_fields;
        }
    }
    local.parameter = !!input->parameter;
    local.has_scope = !!input->has_scope;
    if (!local.has_scope)
        local.scope_begin = local.scope_end = 0;
    if (!meo_debug_map_append((void **)&map->locals, &map->local_count,
                              &map->local_capacity, sizeof(local), &local)) {
        meo_debug_map_release_local(&local);
        return MEO_DEBUG_MAP_NO_ID;
    }
    return (uint32_t)(map->local_count - 1);
fail_fields:
    meo_debug_map_release_local(&local);
    return MEO_DEBUG_MAP_NO_ID;
}

uint32_t meo_debug_map_add_handler(MeoDebugMap *map, const MeoDebugHandler *handler) {
    if (!map || !handler || handler->function_id >= map->function_count ||
        handler->source_id >= map->source_count ||
        handler->kind > MEO_DEBUG_HANDLER_FINALLY ||
        handler->try_begin > handler->try_end || handler->begin > handler->end ||
        map->handler_count >= (size_t)UINT32_MAX)
        return MEO_DEBUG_MAP_NO_ID;
    if (!meo_debug_map_append((void **)&map->handlers, &map->handler_count,
                              &map->handler_capacity, sizeof(*handler), handler))
        return MEO_DEBUG_MAP_NO_ID;
    return (uint32_t)(map->handler_count - 1);
}

uint32_t meo_debug_map_add_throw_site(MeoDebugMap *map,
                                      const MeoDebugThrowSite *site) {
    if (!map || !site || site->function_id >= map->function_count ||
        site->source_id >= map->source_count ||
        site->kind > MEO_DEBUG_THROW_SITE_RETHROW || site->begin > site->end ||
        map->throw_site_count >= (size_t)UINT32_MAX)
        return MEO_DEBUG_MAP_NO_ID;
    MeoDebugThrowSite copy = *site;
    copy.exception_type = NULL;
    copy.literal_message = NULL;
    copy.field_count = 0;
    copy.fields = NULL;
    if (site->exception_type) {
        copy.exception_type = meo_debug_map_duplicate(site->exception_type);
        if (!copy.exception_type)
            return MEO_DEBUG_MAP_NO_ID;
    }
    if (site->literal_message) {
        copy.literal_message = meo_debug_map_duplicate(site->literal_message);
        if (!copy.literal_message) {
            free((void *)copy.exception_type);
            return MEO_DEBUG_MAP_NO_ID;
        }
    }
    if (site->field_count) {
        if (!site->fields || site->field_count > SIZE_MAX / sizeof(MeoDebugField)) {
            free((void *)copy.exception_type);
            free((void *)copy.literal_message);
            return MEO_DEBUG_MAP_NO_ID;
        }
        copy.fields = calloc(site->field_count, sizeof(*copy.fields));
        if (!copy.fields) {
            free((void *)copy.exception_type);
            free((void *)copy.literal_message);
            return MEO_DEBUG_MAP_NO_ID;
        }
        copy.field_count = site->field_count;
        for (size_t i = 0; i < site->field_count; ++i) {
            const MeoDebugField *source = &site->fields[i];
            if (!source->name || !source->c_name || !source->type ||
                source->ownership > MEO_DEBUG_OWNERSHIP_UNKNOWN)
                goto fail_site;
            ((MeoDebugField *)copy.fields)[i].name =
                meo_debug_map_duplicate(source->name);
            ((MeoDebugField *)copy.fields)[i].c_name =
                meo_debug_map_duplicate(source->c_name);
            ((MeoDebugField *)copy.fields)[i].type =
                meo_debug_map_duplicate(source->type);
            ((MeoDebugField *)copy.fields)[i].ownership = source->ownership;
            if (!copy.fields[i].name || !copy.fields[i].c_name || !copy.fields[i].type)
                goto fail_site;
        }
    }
    if (!meo_debug_map_append((void **)&map->throw_sites, &map->throw_site_count,
                              &map->throw_site_capacity, sizeof(copy), &copy)) {
        free((void *)copy.exception_type);
        free((void *)copy.literal_message);
        for (size_t i = 0; i < copy.field_count; ++i) {
            free((void *)copy.fields[i].name);
            free((void *)copy.fields[i].c_name);
            free((void *)copy.fields[i].type);
        }
        free((void *)copy.fields);
        return MEO_DEBUG_MAP_NO_ID;
    }
    return (uint32_t)(map->throw_site_count - 1);
fail_site:
    free((void *)copy.exception_type);
    free((void *)copy.literal_message);
    for (size_t i = 0; i < copy.field_count; ++i) {
        free((void *)copy.fields[i].name);
        free((void *)copy.fields[i].c_name);
        free((void *)copy.fields[i].type);
    }
    free((void *)copy.fields);
    return MEO_DEBUG_MAP_NO_ID;
}

int meo_debug_map_set_generated(MeoDebugMap *map, uint32_t statement_id,
                                uint32_t begin_line, uint32_t end_line) {
    if (!map || statement_id >= map->statement_count || !begin_line ||
        end_line < begin_line)
        return 0;
    map->statements[statement_id].has_generated = 1;
    map->statements[statement_id].generated_begin_line = begin_line;
    map->statements[statement_id].generated_end_line = end_line;
    return 1;
}

size_t meo_debug_map_source_count(const MeoDebugMap *map) { return map ? map->source_count : 0; }
const MeoDebugSource *meo_debug_map_sources(const MeoDebugMap *map) { return map ? map->sources : NULL; }
size_t meo_debug_map_function_count(const MeoDebugMap *map) { return map ? map->function_count : 0; }
const MeoDebugFunction *meo_debug_map_functions(const MeoDebugMap *map) { return map ? map->functions : NULL; }
size_t meo_debug_map_statement_count(const MeoDebugMap *map) { return map ? map->statement_count : 0; }
const MeoDebugStatement *meo_debug_map_statements(const MeoDebugMap *map) { return map ? map->statements : NULL; }
size_t meo_debug_map_local_count(const MeoDebugMap *map) { return map ? map->local_count : 0; }
const MeoDebugLocal *meo_debug_map_locals(const MeoDebugMap *map) { return map ? map->locals : NULL; }
size_t meo_debug_map_handler_count(const MeoDebugMap *map) { return map ? map->handler_count : 0; }
const MeoDebugHandler *meo_debug_map_handlers(const MeoDebugMap *map) {
    return map ? map->handlers : NULL;
}
size_t meo_debug_map_throw_site_count(const MeoDebugMap *map) {
    return map ? map->throw_site_count : 0;
}
const MeoDebugThrowSite *meo_debug_map_throw_sites(const MeoDebugMap *map) {
    return map ? map->throw_sites : NULL;
}
const char *meo_debug_map_compiler_name(const MeoDebugMap *map) { return map ? map->compiler_name : NULL; }
const char *meo_debug_map_compiler_version(const MeoDebugMap *map) { return map ? map->compiler_version : NULL; }
uint64_t meo_debug_map_stdlib_revision(const MeoDebugMap *map) { return map ? map->stdlib_revision : 0; }
const char *meo_debug_map_source_root(const MeoDebugMap *map) { return map ? map->source_root : NULL; }
const char *meo_debug_map_source_root_convention(const MeoDebugMap *map) {
    return map ? map->source_root_convention : NULL;
}

int meo_map_stamp_source(MeoDebugMap *map, size_t id, uint64_t stamp) {
    uint64_t empty = 0;
    if (id >= map->source_count || !stamp) return 0;
    while (map->stamp_count <= id)
        if (!meo_debug_map_append((void **)&map->stamps, &map->stamp_count,
                                  &map->stamp_capacity, sizeof(empty), &empty))
            return 0;
    map->stamps[id] = stamp;
    return 1;
}

uint64_t meo_map_source_stamp(const MeoDebugMap *map, size_t id) {
    return id < map->stamp_count ? map->stamps[id] : 0;
}
