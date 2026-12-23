/* Exercise otherwise inaccessible boundaries of the private, synchronous view. */
#define main fixture_main
#include "program.c"
#undef main

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    VoString input = vo_string_view("a\0b", 3);
    VoEmbeddedList list = {0};
    vo_list_configure_storage(&list, sizeof input, vo_list_drop_text);
    list.storage = (unsigned char *)&input;
    list.count = list.capacity = 1;
    VoOwner guard, nested;
    VoOwner *mark = vo_owners;
    if (!strcmp(argv[1], "extent")) list.count = 2;
    if (!strcmp(argv[1], "overflow")) list.capacity = SIZE_MAX;
    if (!strcmp(argv[1], "generation")) vo_string_list_generation = UINT64_MAX;
    uint64_t view = vo_string_list_begin(&guard, &list);
    struct vo4_utf8_view item = vo_string_list_at(view, 0);
    if (item.length != 3 || memcmp(item.bytes, "a\0b", 3)) return 3;
    if (!strcmp(argv[1], "index")) vo_string_list_at(view, SIZE_MAX);
    if (!strcmp(argv[1], "write")) vo_list_set_stored(&list, 0, &input);
    if (!strcmp(argv[1], "nested")) vo_string_list_begin(&nested, &list);
    if (vo_list_reserve(&list, 2) != VO_EMBED_ITERATING ||
        vo_list_clear(&list) != VO_EMBED_ITERATING ||
        vo_list_remove(&list, 0) != VO_EMBED_ITERATING ||
        vo_list_add_stored(&list, &input) != VO_EMBED_ITERATING) return 4;
    vo_cleanup_to(mark);
    if (list.active_iterators || vo_string_list_source || vo_owners != mark) return 5;
    if (!strcmp(argv[1], "expired")) vo_string_list_count(view);
    if (!strcmp(argv[1], "stale")) {
        vo_string_list_begin(&guard, &list);
        vo_string_list_at(view, 0);
    }
    /* Overflow is reported by the sink before reading any bytes. */
    VoString out = {0}, scratch = {0};
    VoSinkState state = {&out, &scratch, 0};
    struct vo4_string_sink sink = vo_sink_open(&state);
    if (sink.append(sink.context, "x", SIZE_MAX) || state.failed != 1 || out.bytes) return 6;
    return strcmp(argv[1], "ok") != 0;
}
