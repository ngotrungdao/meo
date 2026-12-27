/* The portable backend implements the fixture's methods without Apple code. */
struct DemoTicket { int64_t _value; int refs, cycle; };
static void mc_drain(void);
#include "audit.h"
static DemoTicket *pending;
static unsigned char data[3];
static DemoTicket *mc_retain(DemoTicket *p) { p->refs++; return p; }
static void mc_release(DemoTicket *p) {
    if (!--p->refs) { destroyed++; free(p); }
}
static void mc_drain(void) {
    if (pending) mc_release(pending);
    pending = NULL;
    memset(data, 0, sizeof data);
}
static DemoTicket *mc_alloc_DemoTicket(void) {
    DemoTicket *p = calloc(1, sizeof *p);
    if (p) { made++; p->refs = 1; }
    return p;
}
static DemoTicket *mc_DemoTicket_i_initWithNumber_(DemoTicket *p, int64_t n);
static DemoTicket *mc_DemoTicket_c_newTicket_(int64_t n) {
    if (n == -1 || fault_at("create")) return NULL;
    DemoTicket *p = mc_alloc_DemoTicket();
    return p ? mc_DemoTicket_i_initWithNumber_(p, n) : NULL;
}
static DemoTicket *mc_DemoTicket_i_initWithNumber_(DemoTicket *p, int64_t n) {
    if (n == -1 || fault_at("init")) { mc_release(p); return NULL; }
    if (n == -2) { mc_release(p); return mc_DemoTicket_c_newTicket_(42); }
    p->_value = n;
    return p;
}
static DemoTicket *mc_DemoTicket_i_copyTicket(DemoTicket *p) {
    return p->_value == 55 ? mc_retain(p) : mc_DemoTicket_c_newTicket_(p->_value);
}
static DemoTicket *mc_retain_DemoTicket_i_alias(DemoTicket *p) { return p; }
static DemoTicket *mc_retain_DemoTicket_c_temporary_(int64_t n) {
    DemoTicket *inner = mc_DemoTicket_c_newTicket_(0);
    if (inner) mc_release(inner);
    nested++;
    return pending = mc_DemoTicket_c_newTicket_(n);
}
static int mc_DemoTicket_c_accept_(DemoTicket *p) {
    int status = p->_value == 9 ? -9 : 0;
    mc_release(p);
    return status;
}
static const unsigned char *mc_DemoTicket_i_bytes(DemoTicket *p) {
    data[0] = 65;
    data[2] = 90;
    return !p->_value || p->_value == 66 ? NULL : data;
}
static uint64_t mc_DemoTicket_i_length(DemoTicket *p) {
    return p->_value == 99 ? UINT64_MAX : p->_value ? 3 : 0;
}
struct MbAnswer mb_DemoTicket_i_value(struct MbOwner_DemoTicket *p) {
    return (struct MbAnswer){0, p->object->_value, 0};
}
struct MbAnswer mb_DemoTicket_i_setValue_(struct MbOwner_DemoTicket *p, int64_t n) {
    p->object->_value = n;
    return (struct MbAnswer){0};
}
struct MbAnswer mb_DemoTicket_i_linkCycle(struct MbOwner_DemoTicket *p) {
    if (!p->object->cycle) { mc_retain(p->object); p->object->cycle = 1; }
    return (struct MbAnswer){0, 1, 0};
}
struct MbAnswer mb_DemoTicket_i_unlinkCycle(struct MbOwner_DemoTicket *p) {
    if (p->object->cycle) { p->object->cycle = 0; mc_release(p->object); }
    return (struct MbAnswer){0};
}
