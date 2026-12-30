/* Test the adapter's private memory reader and index with fixed local
   data. Do not add fault-injection or a private test API to the driver. */
#include "../../../../driver/debug/debug_view.c"
#include <assert.h>

extern int fail_handle_index, fail_handle_storage;

void debug_task_graph_probe(void) {
    MeoDebugView v = {0};
    v.next_handle = 65534;
    DebugHandle h = {.task_node=TASK_FIELDS, .task_layout=1};
    fail_handle_index = 1;
    assert(!publish_handle(&v, h) && !v.handles && !v.handle_index);
    for (unsigned i = 0; i < 64; ++i) {
        h.task_cursor = i*8;
        assert(publish_handle(&v, h) == 65535+i);
    }
    h.task_cursor = 800;
    fail_handle_storage = 1;
    assert(!publish_handle(&v, h) && v.handle_count == 64);
    assert(lookup_handle(&v, 65536, 0).task_cursor == 8);
    unsigned id = publish_handle(&v, h);
    assert(id && publish_handle(&v, h) == id && v.handle_count == 65);
    rollback_handles(&v, 63);
    assert(!lookup_handle(&v, id, 0).id && lookup_handle(&v, 65536, 0).id == 65536);
    assert(publish_handle(&v, h) == id-1);
    invalidate_handles(&v);
    assert(!lookup_handle(&v, id-1, 0).id && publish_handle(&v, h) == id);
    invalidate_handles(&v);
    v.next_handle = 0x7fffffff;
    assert(!publish_handle(&v, h));
    invalidate_handles(&v);

    uint64_t header[TASK_WORDS] = {0x4d544b03,1,1,0x8000,0,0,0,0,1,1,0,1,0,0,0,0,1,
                                   0x9000,1,0xa000,1};
    assert(valid_tasks(&v, header));
    header[18] = UINT64_MAX;
    assert(!valid_tasks(&v, header));
    header[18] = 1;
    header[20] = UINT64_MAX;
    assert(!valid_tasks(&v, header));
    header[20] = 1;
    TaskPage p = {.graph=header+17};
    uint64_t shape[MEO_TASK_TYPE_WORDS] = {MEO_TASK_STRUCT,8,0,0,1};
    uint64_t edge[MEO_TASK_EDGE_WORDS] = {1,0,8,0,0,0,0,0};
    p.cache[0] = (TaskBlock){0x9000,sizeof(shape),(unsigned char *)shape};
    p.cache[1] = (TaskBlock){0xa000,sizeof(edge),(unsigned char *)edge};
    p.count = 2;
    assert(task_type(&p,1) == shape && !task_type(&p,0) && !task_type(&p,2));
    assert(task_edge(&p,shape,0) == edge && !task_edge(&p,shape,1));
    assert(!task_member(&v,&p,NULL,h,edge,NULL,0xb000,8,0));
    edge[0] = 2;
    assert(!task_edge(&p,shape,0));
    edge[0] = 1;
    edge[1] = UINT64_MAX;
    assert(!task_edge(&p,shape,0));
    shape[3] = UINT64_MAX;
    assert(!task_type(&p,1));
    assert(!task_range(UINT64_MAX-7,1,8) && !task_range(8,UINT64_MAX,8));
    assert(!p.need && !v.handle_count);
}
