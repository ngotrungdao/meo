static MEO_RUNTIME_THREAD_LOCAL uint64_t meo_string_list_generation;
static MEO_RUNTIME_THREAD_LOCAL MeoRuntimeState *meo_string_list_runtime;

static void meo_string_list_end(void *source) {
    MeoEmbeddedList *list = source;
    if (meo_string_list_source != list || !list->active_iterators)
        meo_require_list(MEO_EMBED_INVALID_WEAK);
    --list->active_iterators;
    meo_string_list_source = NULL;
    meo_string_list_runtime = NULL;
}

static uint64_t meo_string_list_begin(MeoOwner *owner, MeoEmbeddedList *list) {
    if (meo_string_list_source) meo_require_list(MEO_EMBED_ITERATING);
    if (!list || list->element_size != sizeof(MeoString) || list->drop_element != meo_list_drop_text ||
        list->count > list->capacity || list->capacity > SIZE_MAX / sizeof(MeoString) ||
        (list->count && !list->storage)) meo_require_list(MEO_EMBED_BOUNDS);
    if (list->active_iterators == SIZE_MAX || meo_string_list_generation == UINT64_MAX)
        meo_require_list(MEO_EMBED_LIMIT);
    ++list->active_iterators;
    meo_string_list_source = list;
    meo_string_list_runtime = meo_active_runtime;
    meo_track_value(owner, list, meo_string_list_end, NULL);
    return ++meo_string_list_generation;
}

static size_t meo_string_list_count(uint64_t view) {
    if (!meo_string_list_source || meo_active_runtime != meo_string_list_runtime ||
        view != meo_string_list_generation) meo_require_list(MEO_EMBED_BOUNDS);
    return meo_string_list_source->count;
}

static struct meo_utf8_view meo_string_list_at(uint64_t view, size_t index) {
    if (index >= meo_string_list_count(view)) meo_require_list(MEO_EMBED_BOUNDS);
    const MeoString *items = (const MeoString *)meo_string_list_source->storage;
    return (struct meo_utf8_view){items[index].bytes, items[index].length};
}
