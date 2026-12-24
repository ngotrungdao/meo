static VO4_RUNTIME_THREAD_LOCAL uint64_t vo_string_list_generation;
static VO4_RUNTIME_THREAD_LOCAL VoRuntimeState *vo_string_list_runtime;

static void vo_string_list_end(void *source) {
    VoEmbeddedList *list = source;
    if (vo_string_list_source != list || !list->active_iterators)
        vo_require_list(VO_EMBED_INVALID_WEAK);
    --list->active_iterators;
    vo_string_list_source = NULL;
    vo_string_list_runtime = NULL;
}

static uint64_t vo_string_list_begin(VoOwner *owner, VoEmbeddedList *list) {
    if (vo_string_list_source) vo_require_list(VO_EMBED_ITERATING);
    if (!list || list->element_size != sizeof(VoString) || list->drop_element != vo_list_drop_text ||
        list->count > list->capacity || list->capacity > SIZE_MAX / sizeof(VoString) ||
        (list->count && !list->storage)) vo_require_list(VO_EMBED_BOUNDS);
    if (list->active_iterators == SIZE_MAX || vo_string_list_generation == UINT64_MAX)
        vo_require_list(VO_EMBED_LIMIT);
    ++list->active_iterators;
    vo_string_list_source = list;
    vo_string_list_runtime = vo_active_runtime;
    vo_track_value(owner, list, vo_string_list_end, NULL);
    return ++vo_string_list_generation;
}

static size_t vo_string_list_count(uint64_t view) {
    if (!vo_string_list_source || vo_active_runtime != vo_string_list_runtime ||
        view != vo_string_list_generation) vo_require_list(VO_EMBED_BOUNDS);
    return vo_string_list_source->count;
}

static struct vo4_utf8_view vo_string_list_at(uint64_t view, size_t index) {
    if (index >= vo_string_list_count(view)) vo_require_list(VO_EMBED_BOUNDS);
    const VoString *items = (const VoString *)vo_string_list_source->storage;
    return (struct vo4_utf8_view){items[index].bytes, items[index].length};
}
