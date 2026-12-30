#ifndef MEO_DISPATCH_TRIAL_H
#define MEO_DISPATCH_TRIAL_H
#include <stdint.h>
#ifdef _WIN32
#ifdef TRIAL_BUILD
#define TRIAL_API __declspec(dllexport)
#else
#define TRIAL_API
#endif
#else
#define TRIAL_API __attribute__((visibility("default")))
#endif

struct Trial;
struct Answer {
    int status;
    int present;
    int64_t integer;
    double real;
};

/* Private test package. Bind once on the main thread before starting workers.
   Each successful open owns one cache and one private object. */
TRIAL_API int trial_start(void);
TRIAL_API struct Trial *trial_open(int fault);
TRIAL_API void trial_close(struct Trial *owner);
TRIAL_API struct Answer trial_call(struct Trial *owner, int operation, int first,
                                    int64_t number, float factor, double multiplier);
TRIAL_API int trial_status(void);
TRIAL_API int trial_live(void);
#endif
