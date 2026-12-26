/* A mapped stop publishes only the current row. Parked frames and locals
   remain on their owning stacks and are read lazily by the adapter. */
static void meo_debug_task_refresh(const uint64_t graph[4]) {
    uint64_t *header = meo_active_runtime->debug_tasks;
    header[0] = 0;
    MeoTask *self = meo_current;
    if (!self || !self->debug_id) return;
    header[1] = self->debug_isolate;
    header[2] = self->debug_id;
    uint64_t *row = header + 8;
    row[0] = self->debug_id;
    row[1] = self->debug_isolate;
    row[2] = self->debug_parent;
    row[3] = 1;
    row[5] = (self->co.cancel_requested || self->co.outcome == MEO_CO_CANCELLED) |
             (self->atomic_depth ? 2 : 0) | (self->co.finally_depth ? 4 : 0);
    row[6] = (row[5] & 1) ? 0 : (uintptr_t)meo_debug_caller(meo_exception_frames);
    for (unsigned i = 0; i < 4; ++i) header[17+i] = graph[i];
    header[0] = 0x4d544b03;
}
