#include <stdint.h>
#include <stddef.h>
typedef struct {
    const char *operation;
    int64_t code, value;
    unsigned interest, arm, again;
} MeoReadyResult;
typedef struct {
    enum { MEO_READY_INT64, MEO_READY_BOOL, MEO_READY_STRING } kind;
    union { int64_t number; int boolean; struct { const char *bytes; size_t length; } text; } value;
} MeoReadyArgument;
typedef struct {
    uintptr_t handle, created;
    const char *text;
    size_t size;
    int64_t number;
    const unsigned char *input;
    unsigned char *output;
    unsigned phase;
    const MeoReadyArgument *arguments;
    size_t argument_count;
} MeoReadyCall;
typedef MeoReadyResult (*MeoReadyStep)(MeoReadyCall *);
typedef struct {
    uint64_t id;
    uintptr_t fd;
    unsigned kind;
    int registered;
} MeoReadyInterest;
typedef struct {
    uintptr_t invalid;
    int closed, busy, argument, timeout;
    const char *close_error;
    MeoReadyResult (*release)(uintptr_t);
    int (*arm)(MeoReadyInterest *);
    void (*disarm)(MeoReadyInterest *);
    void (*drain)(void);
} MeoReadyProvider;
typedef struct MeoReadyCleanup {
    struct MeoReadyCleanup *next;
    void (*release)(void);
} MeoReadyCleanup;
static void meo_ready_cleanup(MeoReadyCleanup *, void (*)(void));
static int meo_ready_reserve(uint64_t, size_t);
static void meo_ready_oom(void);
typedef struct MeoEventWatch {
    uint64_t id;
#ifdef _WIN32
    void *registration;
#else
    struct MeoEventWatch *next, **link;
    int fd, events, cancelled, error;
#endif
} MeoEventWatch;
static int meo_event_arm(MeoEventWatch *, uint64_t, uintptr_t, int);
static int meo_event_disarm(MeoEventWatch *);
static void meo_ready_notify(uint64_t id);
static void meo_ready_lock(void);
static void meo_ready_unlock(void);
static void meo_ready_report(const char *, int);
