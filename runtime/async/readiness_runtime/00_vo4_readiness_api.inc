#include <stdint.h>
#include <stddef.h>
typedef struct {
    const char *operation;
    int64_t code, value;
    unsigned interest, arm, again;
} Vo4ReadyResult;
typedef struct {
    enum { VO4_READY_INT64, VO4_READY_BOOL, VO4_READY_STRING } kind;
    union { int64_t number; int boolean; struct { const char *bytes; size_t length; } text; } value;
} Vo4ReadyArgument;
typedef struct {
    uintptr_t handle, created;
    const char *text;
    size_t size;
    int64_t number;
    const unsigned char *input;
    unsigned char *output;
    unsigned phase;
    const Vo4ReadyArgument *arguments;
    size_t argument_count;
} Vo4ReadyCall;
typedef Vo4ReadyResult (*Vo4ReadyStep)(Vo4ReadyCall *);
typedef struct {
    uint64_t id;
    uintptr_t fd;
    unsigned kind;
    int registered;
} Vo4ReadyInterest;
typedef struct {
    uintptr_t invalid;
    int closed, busy, argument, timeout;
    const char *close_error;
    Vo4ReadyResult (*release)(uintptr_t);
    int (*arm)(Vo4ReadyInterest *);
    void (*disarm)(Vo4ReadyInterest *);
    void (*drain)(void);
} Vo4ReadyProvider;
typedef struct Vo4ReadyCleanup {
    struct Vo4ReadyCleanup *next;
    void (*release)(void);
} Vo4ReadyCleanup;
static void vo4_ready_cleanup(Vo4ReadyCleanup *, void (*)(void));
static int vo4_ready_reserve(uint64_t, size_t);
static void vo4_ready_oom(void);
typedef struct Vo4EventWatch {
    uint64_t id;
#ifdef _WIN32
    void *registration;
#else
    struct Vo4EventWatch *next, **link;
    int fd, events, cancelled, error;
#endif
} Vo4EventWatch;
static int vo4_event_arm(Vo4EventWatch *, uint64_t, uintptr_t, int);
static int vo4_event_disarm(Vo4EventWatch *);
static void vo4_ready_notify(uint64_t id);
static void vo4_ready_lock(void);
static void vo4_ready_unlock(void);
static void vo4_ready_report(const char *, int);
