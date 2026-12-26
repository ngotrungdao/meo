#ifndef MEO_TEST_PROCESS_H
#define MEO_TEST_PROCESS_H

/* A non-null index selects one machine-mode case. The child never owns
   the JSON output or cancellation stream. A negative status is a host error. */
int meo_test_run(const char *path, const char *index, int cancellable, int *cancelled);
int meo_test_cancel_requested(void);

#endif
