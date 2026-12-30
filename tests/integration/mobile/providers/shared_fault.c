/* Exercise the same package C as the SDK integration. */
#include "shared.h"
#include <stdio.h>
#include <stdlib.h>
void shared_arm(unsigned, int);
unsigned shared_finish(void);
size_t shared_peak(void);
void shared_exclusion(void *);

static int check(unsigned fail, int persistent) {
    shared_arm(fail, persistent);
    meo_context *ctx = NULL;
    meo_buffer output = {0};
    meo_status status = meo_p6_shared_context_create(&ctx);
    if (status == MEO_OK)
        status = meo_p6_shared_report(ctx, (const unsigned char *)"ok", 2, &output);
    if (!fail) shared_exclusion(ctx);
    if (status != MEO_OK && (output.data || output.length)) abort();
    if (status == MEO_OK && (!output.data || output.length != 9)) abort();
    if (output.data && meo_p6_shared_buffer_release(&output) != MEO_OK) abort();
    if (ctx && meo_p6_shared_context_destroy(ctx) != MEO_OK) abort();
    if (!fail && status != MEO_OK) abort();
    if (fail && status != MEO_FATAL && status != MEO_FAILED && status != MEO_EXCEPTION) abort();
    return (int)shared_finish();
}

int main(void) {
    int calls = check(0, 0);
    if (calls < 2 || calls > 2000) return 1;
    for (int i = 1; i <= calls; ++i) {
        fprintf(stderr, "fault %d\n", i);
        check(i, 0);
        check(i, 1);
    }
    if (check(0, 0) != calls) return 1;
    printf("PASS %d allocation faults, peak %zu bytes, zero live blocks and bytes, clean retry\n", 2 * calls, shared_peak());
}
