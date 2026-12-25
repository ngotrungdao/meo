/* Exercise otherwise inaccessible boundaries of the private, synchronous view. */
#define main fixture_main
#include "program.c"
#undef main

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    MeoString input = meo_string_view("a\0b", 3);
    MeoEmbeddedList list = {0};
    meo_list_configure_storage(&list, sizeof input, meo_list_drop_text);
    list.storage = (unsigned char *)&input;
    list.count = list.capacity = 1;
    MeoOwner guard, nested;
    MeoOwner *mark = meo_owners;
    if (!strcmp(argv[1], "extent")) list.count = 2;
    if (!strcmp(argv[1], "overflow")) list.capacity = SIZE_MAX;
    if (!strcmp(argv[1], "generation")) meo_string_list_generation = UINT64_MAX;
    uint64_t view = meo_string_list_begin(&guard, &list);
    struct meo_utf8_view item = meo_string_list_at(view, 0);
    if (item.length != 3 || memcmp(item.bytes, "a\0b", 3)) return 3;
    if (!strcmp(argv[1], "index")) meo_string_list_at(view, SIZE_MAX);
    if (!strcmp(argv[1], "write")) meo_list_set_stored(&list, 0, &input);
    if (!strcmp(argv[1], "nested")) meo_string_list_begin(&nested, &list);
    if (meo_list_reserve(&list, 2) != MEO_EMBED_ITERATING ||
        meo_list_clear(&list) != MEO_EMBED_ITERATING ||
        meo_list_remove(&list, 0) != MEO_EMBED_ITERATING ||
        meo_list_add_stored(&list, &input) != MEO_EMBED_ITERATING) return 4;
    meo_cleanup_to(mark);
    if (list.active_iterators || meo_string_list_source || meo_owners != mark) return 5;
    if (!strcmp(argv[1], "expired")) meo_string_list_count(view);
    if (!strcmp(argv[1], "stale")) {
        meo_string_list_begin(&guard, &list);
        meo_string_list_at(view, 0);
    }
    /* Overflow is reported by the sink before reading any bytes. */
    MeoString out = {0}, scratch = {0};
    MeoSinkState state = {&out, &scratch, 0};
    struct meo_string_sink sink = meo_sink_open(&state);
    if (sink.append(sink.context, "x", SIZE_MAX) || state.failed != 1 || out.bytes) return 6;
    return strcmp(argv[1], "ok") != 0;
}
