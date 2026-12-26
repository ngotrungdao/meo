#include "debug_map.h"
#include <stdio.h>

static int json_string(FILE *output, const char *text) {
    if (fputc('"', output) == EOF)
        return 0;
    for (const unsigned char *cursor = (const unsigned char *)text; *cursor; ++cursor) {
        int written;
        switch (*cursor) {
            case '"': written = fputs("\\\"", output); break;
            case '\\': written = fputs("\\\\", output); break;
            case '\b': written = fputs("\\b", output); break;
            case '\f': written = fputs("\\f", output); break;
            case '\n': written = fputs("\\n", output); break;
            case '\r': written = fputs("\\r", output); break;
            case '\t': written = fputs("\\t", output); break;
            default:
                if (*cursor < 0x20)
                    written = fprintf(output, "\\u%04x", *cursor);
                else
                    written = fputc(*cursor, output);
                break;
        }
        if (written < 0)
            return 0;
    }
    return fputc('"', output) != EOF;
}

static const char *ownership_name(MeoDebugOwnership ownership) {
    switch (ownership) {
        case MEO_DEBUG_OWNERSHIP_VALUE: return "value";
        case MEO_DEBUG_OWNERSHIP_STRONG: return "strong";
        case MEO_DEBUG_OWNERSHIP_WEAK: return "weak";
        case MEO_DEBUG_OWNERSHIP_EMBEDDED: return "embedded";
        case MEO_DEBUG_OWNERSHIP_BORROWED: return "borrowed";
        case MEO_DEBUG_OWNERSHIP_NATIVE: return "native";
        case MEO_DEBUG_OWNERSHIP_UNKNOWN: return "unknown";
    }
    return NULL;
}

static int valid_map(const MeoDebugMap *map) {
    if (!map || !map->compiler_name || !map->compiler_version ||
        !map->source_root || !map->source_root_convention)
        return 0;
    for (size_t i = 0; i < map->source_count; ++i)
        if (!map->sources[i].path || !map->sources[i].encoding)
            return 0;
    for (size_t i = 0; i < map->function_count; ++i) {
        const MeoDebugFunction *function = &map->functions[i];
        if (!function->name || !function->qualified_name || !function->c_symbol ||
            function->source_id >= map->source_count || function->begin > function->end ||
            ((function->generic_origin || function->specialization_id ||
              function->generic_argument_count) &&
             (!function->generic_origin || !*function->generic_origin)) ||
            (function->generic_argument_count && !function->generic_arguments))
            return 0;
    }
    for (size_t i = 0; i < map->statement_count; ++i) {
        const MeoDebugStatement *statement = &map->statements[i];
        if (statement->function_id >= map->function_count ||
            statement->source_id >= map->source_count || statement->begin > statement->end ||
            (statement->has_generated &&
             (!statement->generated_begin_line ||
              statement->generated_end_line < statement->generated_begin_line)))
            return 0;
    }
    for (size_t i = 0; i < map->local_count; ++i) {
        const MeoDebugLocal *local = &map->locals[i];
        if (local->function_id >= map->function_count ||
            local->source_id >= map->source_count || !local->name || !local->c_name ||
            !local->type || !ownership_name(local->ownership) ||
            (local->has_scope && local->scope_begin > local->scope_end) ||
            (local->field_count && !local->fields))
            return 0;
        for (size_t j = 0; j < local->field_count; ++j)
            if (!local->fields[j].name || !local->fields[j].c_name ||
                !local->fields[j].type || !ownership_name(local->fields[j].ownership))
                return 0;
    }
    for (size_t i = 0; i < map->handler_count; ++i) {
        const MeoDebugHandler *handler = &map->handlers[i];
        if (handler->function_id >= map->function_count ||
            handler->source_id >= map->source_count ||
            handler->kind > MEO_DEBUG_HANDLER_FINALLY ||
            handler->try_begin > handler->try_end || handler->begin > handler->end)
            return 0;
    }
    for (size_t i = 0; i < map->throw_site_count; ++i) {
        const MeoDebugThrowSite *site = &map->throw_sites[i];
        if (site->function_id >= map->function_count ||
            site->source_id >= map->source_count ||
            site->kind > MEO_DEBUG_THROW_SITE_RETHROW || site->begin > site->end)
            return 0;
        for (size_t j = 0; j < site->field_count; ++j)
            if (!site->fields || !site->fields[j].name || !site->fields[j].c_name ||
                !site->fields[j].type ||
                !ownership_name(site->fields[j].ownership))
                return 0;
    }
    return 1;
}

int meo_debug_map_write(const MeoDebugMap *map, FILE *output) {
    if (!output || !valid_map(map)) {
        fputs("cannot write an incomplete or invalid debug map\n", stderr);
        return 0;
    }
    fputs("{\n  \"format\": \"meo-debug-map\",\n  \"version\": ", output);
    fprintf(output, "%u", MEO_DEBUG_MAP_VERSION);
    fputs(",\n  \"compiler\": {\"name\": ", output);
    if (!json_string(output, map->compiler_name))
        return 0;
    fputs(", \"version\": ", output);
    if (!json_string(output, map->compiler_version))
        return 0;
    fprintf(output, ", \"stdlib_revision\": %llu},\n",
            (unsigned long long)map->stdlib_revision);
    fputs("  \"source_root\": {\"path\": ", output);
    if (!json_string(output, map->source_root))
        return 0;
    fputs(", \"convention\": ", output);
    if (!json_string(output, map->source_root_convention))
        return 0;
    fputs("},\n  \"sources\": [", output);
    for (size_t i = 0; i < map->source_count; ++i) {
        const MeoDebugSource *source = &map->sources[i];
        fputs(i ? ",\n    {\"id\": " : "\n    {\"id\": ", output);
        fprintf(output, "%zu, \"path\": ", i);
        if (!json_string(output, source->path))
            return 0;
        fputs(", \"encoding\": ", output);
        if (!json_string(output, source->encoding))
            return 0;
        uint64_t stamp = meo_map_source_stamp(map, i);
        if (stamp)
            fprintf(output, ", \"stamp\": %llu", (unsigned long long)stamp);
        fputc('}', output);
    }
    if (map->source_count)
        fputs("\n  ", output);
    fputs("],\n  \"functions\": [", output);
    for (size_t i = 0; i < map->function_count; ++i) {
        const MeoDebugFunction *function = &map->functions[i];
        fputs(i ? ",\n    {\"id\": " : "\n    {\"id\": ", output);
        fprintf(output, "%zu, \"name\": ", i);
        if (!json_string(output, function->name))
            return 0;
        fputs(", \"qualified_name\": ", output);
        if (!json_string(output, function->qualified_name))
            return 0;
        fputs(", \"c_symbol\": ", output);
        if (!json_string(output, function->c_symbol))
            return 0;
        fprintf(output, ", \"source_id\": %u, \"begin\": %llu, \"end\": %llu, \"synthetic\": %s,",
                function->source_id, (unsigned long long)function->begin,
                (unsigned long long)function->end, function->synthetic ? "true" : "false");
        if (function->generic_origin) {
            fputs(" \"generic\": {\"origin\": ", output);
            if (!json_string(output, function->generic_origin))
                return 0;
            fprintf(output, ", \"specialization_id\": %u, \"arguments\": [",
                    function->specialization_id);
            for (size_t j = 0; j < function->generic_argument_count; ++j) {
                if (j)
                    fputs(", ", output);
                if (!json_string(output, function->generic_arguments[j]))
                    return 0;
            }
            fputs("]}", output);
        } else {
            fputs(" \"generic\": null", output);
        }
        fputc('}', output);
    }
    if (map->function_count)
        fputs("\n  ", output);
    fputs("],\n  \"statements\": [", output);
    for (size_t i = 0; i < map->statement_count; ++i) {
        const MeoDebugStatement *statement = &map->statements[i];
        fputs(i ? ",\n    {\"id\": " : "\n    {\"id\": ", output);
        fprintf(output,
                "%zu, \"function_id\": %u, \"source_id\": %u, \"begin\": %llu, \"end\": %llu, "
                "\"synthetic\": %s, \"generated\": ",
                i, statement->function_id, statement->source_id,
                (unsigned long long)statement->begin, (unsigned long long)statement->end,
                statement->synthetic ? "true" : "false");
        if (statement->has_generated)
            fprintf(output, "{\"begin_line\": %u, \"end_line\": %u}",
                    statement->generated_begin_line, statement->generated_end_line);
        else
            fputs("null", output);
        fputc('}', output);
    }
    if (map->statement_count)
        fputs("\n  ", output);
    fputs("],\n  \"locals\": [", output);
    for (size_t i = 0; i < map->local_count; ++i) {
        const MeoDebugLocal *local = &map->locals[i];
        fputs(i ? ",\n    {\"id\": " : "\n    {\"id\": ", output);
        fprintf(output, "%zu, \"function_id\": %u, \"source_id\": %u, \"name\": ",
                i, local->function_id, local->source_id);
        if (!json_string(output, local->name))
            return 0;
        fputs(", \"c_name\": ", output);
        if (!json_string(output, local->c_name))
            return 0;
        fputs(", \"type\": ", output);
        if (!json_string(output, local->type))
            return 0;
        fputs(", \"ownership\": ", output);
        if (!json_string(output, ownership_name(local->ownership)))
            return 0;
        fprintf(output, ", \"parameter\": %s, \"scope\": ",
                local->parameter ? "true" : "false");
        if (local->has_scope)
            fprintf(output, "{\"begin\": %llu, \"end\": %llu}",
                    (unsigned long long)local->scope_begin,
                    (unsigned long long)local->scope_end);
        else
            fputs("null", output);
        fputs(", \"fields\": ", output);
        if (local->field_count) {
            fputc('[', output);
            for (size_t j = 0; j < local->field_count; ++j) {
                const MeoDebugField *field = &local->fields[j];
                if (j)
                    fputc(',', output);
                fputs("{\"name\": ", output);
                if (!json_string(output, field->name))
                    return 0;
                fputs(", \"c_name\": ", output);
                if (!json_string(output, field->c_name))
                    return 0;
                fputs(", \"type\": ", output);
                if (!json_string(output, field->type))
                    return 0;
                fputs(", \"ownership\": ", output);
                if (!json_string(output, ownership_name(field->ownership)))
                    return 0;
                fputc('}', output);
            }
            fputc(']', output);
        } else {
            fputs("null", output);
        }
        fputc('}', output);
    }
    if (map->local_count)
        fputs("\n  ", output);
    fputs("],\n  \"handlers\": [", output);
    for (size_t i = 0; i < map->handler_count; ++i) {
        const MeoDebugHandler *handler = &map->handlers[i];
        fprintf(output,
                "%s\n    {\"id\": %zu, \"function_id\": %u, \"source_id\": %u, "
                "\"kind\": \"%s\", \"try_begin\": %llu, \"try_end\": %llu, "
                "\"begin\": %llu, \"end\": %llu}",
                i ? "," : "", i, handler->function_id, handler->source_id,
                handler->kind == MEO_DEBUG_HANDLER_FINALLY ? "finally" : "catch",
                (unsigned long long)handler->try_begin,
                (unsigned long long)handler->try_end,
                (unsigned long long)handler->begin,
                (unsigned long long)handler->end);
    }
    if (map->handler_count)
        fputs("\n  ", output);
    fputs("],\n  \"throws\": [", output);
    for (size_t i = 0; i < map->throw_site_count; ++i) {
        const MeoDebugThrowSite *site = &map->throw_sites[i];
        fprintf(output,
                "%s\n    {\"id\": %zu, \"function_id\": %u, \"source_id\": %u, "
                "\"kind\": \"%s\", \"begin\": %llu, \"end\": %llu",
                i ? "," : "", i, site->function_id, site->source_id,
                site->kind == MEO_DEBUG_THROW_SITE_RETHROW ? "rethrow" : "throw",
                (unsigned long long)site->begin,
                (unsigned long long)site->end);
        fputs(", \"exception_type\": ", output);
        if (site->exception_type) {
            if (!json_string(output, site->exception_type))
                return 0;
        } else {
            fputs("null", output);
        }
        fputs(", \"literal_message\": ", output);
        if (site->literal_message) {
            if (!json_string(output, site->literal_message))
                return 0;
        } else {
            fputs("null", output);
        }
        fputs(", \"fields\": ", output);
        if (site->field_count) {
            fputc('[', output);
            for (size_t j = 0; j < site->field_count; ++j) {
                const MeoDebugField *field = &site->fields[j];
                if (j)
                    fputc(',', output);
                fputs("{\"name\": ", output);
                if (!json_string(output, field->name))
                    return 0;
                fputs(", \"c_name\": ", output);
                if (!json_string(output, field->c_name))
                    return 0;
                fputs(", \"type\": ", output);
                if (!json_string(output, field->type))
                    return 0;
                fputs(", \"ownership\": ", output);
                if (!json_string(output, ownership_name(field->ownership)))
                    return 0;
                fputc('}', output);
            }
            fputc(']', output);
        } else {
            fputs("null", output);
        }
        fputc('}', output);
    }
    if (map->throw_site_count)
        fputs("\n  ", output);
    fputs("]\n}\n", output);
    return !ferror(output);
}
