#include "vectors.h"
struct TransferJob { MbSink *copy; };
static int64_t cpu(void) {
    unsigned char bytes[sizeof input];
    memcpy(bytes, input, sizeof bytes);
    return digest_bytes(bytes, sizeof bytes);
}
struct MbAnswer mb_TransferJob_c_foundation(void) {
    return (struct MbAnswer){0, invalid[0] == 255 ? cpu() : -1, 0};
}
struct MbAnswer mb_TransferJob_c_appkit(void) {
    int events = 1, active = 1;
    if (active) events = events * 10 + 2;
    active = 0;
    events = events * 10 + (active ? 0 : 3);
    return (struct MbAnswer){0, events * 10 + 4, 0};
}
static TransferJob *mc_TransferJob_c_newHeld_(MbSink *copy) {
    TransferJob *job = calloc(1, sizeof *job);
    if (job) job->copy = mb_keep_sink(copy);
    return job;
}
static TransferJob *mc_TransferJob_c_newCopy_(MbSink *copy) {
    TransferJob *job = calloc(1, sizeof *job);
    if (job) mb_deliver(MB_STATE(copy), cpu());
    return job;
}
static void mc_TransferJob_invalidate(TransferJob *job) {
    if (job->copy) {
        if (mb_deliver(MB_STATE(job->copy), cpu()) != 2) abort();
        mb_drop_sink(job->copy);
    }
}
static void mc_release(TransferJob *job) { free(job); }
