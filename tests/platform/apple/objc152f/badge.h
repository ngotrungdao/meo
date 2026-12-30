#ifndef MEO_SAMPLE_BADGE_H
#define MEO_SAMPLE_BADGE_H
#if defined(_WIN32)
# ifdef BADGE_BUILD
#  define BADGE_API __declspec(dllexport)
# else
#  define BADGE_API __declspec(dllimport)
# endif
#else
# define BADGE_API __attribute__((visibility("default")))
#endif

enum {
    BADGE_INVALID = -1, BADGE_MEMORY = -2, BADGE_REGISTRATION = -3,
    BADGE_EXCEPTION = -4, BADGE_THREAD = -5, BADGE_CANCELLED = -6,
    BADGE_STALE = -7, BADGE_LIMIT = -8
};

/* Bind once on the entry thread before starting workers. Every handle
   operation, including close, is synchronous and confined to this thread. */
BADGE_API int badge_start(void);
/* The label is borrowed only until return. Each successful factory
   returns a distinct owner. On NULL, read badge_status on this thread. */
BADGE_API void *badge_create(const char *label);
BADGE_API void *badge_copy(void *source);
BADGE_API int badge_status(void);
/* Queries return a nonnegative value or a negative error. Only a
   numeric ticket may outlive close. A revoked ticket cannot be reused. */
BADGE_API int badge_byte(void *handle, int index);
BADGE_API int badge_query(void *handle);
BADGE_API int badge_ticket(void *handle);
BADGE_API int badge_notify(int ticket, int value);
BADGE_API int badge_cancel(void *handle);
/* Consume once on the owner thread. Clear the caller's slot afterwards.
   NULL is harmless. Wrong-thread attempts leave the owner unchanged. */
BADGE_API void badge_close(void *handle);

#if defined(BADGE_TESTING) || defined(BADGE_BUILD)
enum { BADGE_ALLOC, BADGE_FREE, BADGE_OBJECT, BADGE_DEALLOC, BADGE_ATTACH,
       BADGE_DETACH, BADGE_DELIVERED, BADGE_ACTIVE };
#endif
#ifdef BADGE_TESTING
/* Test instrumentation for the sample, separate from its public Meo API. */
BADGE_API int badge_count(int counter);
BADGE_API int badge_fail_next(int stage);
#endif
#endif
