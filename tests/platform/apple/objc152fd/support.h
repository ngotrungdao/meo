#pragma once
#if defined(_WIN32) && defined(MB_BUILD)
#define TEST_API __declspec(dllexport)
#elif defined(MB_BUILD)
#define TEST_API __attribute__((visibility("default")))
#else
#define TEST_API
#endif
TEST_API int ticket_trial_mode(void);
TEST_API int ticket_audit(int key);
TEST_API void ticket_fault(int site);
TEST_API void ticket_reuse_buffer(void);
#ifdef MB_BUILD
#include <stddef.h>
int fault_at(const char *site);
void *test_alloc(size_t n);
void test_free(void *p);
int close_status(void *ticket);
void event_owner_open(void);
void event_owner_close(void);
void event_pool_enter(void);
void event_pool_leave(void);
void event_buffer_open(void);
void event_buffer_close(void);
void event_retain(void);
void event_release(void);
void event_transfer(void);
#define MB_EVENT(name) event_##name()
#define MB_FAIL(name) fault_at(#name)
#define MB_CLOSE_STATUS(object) close_status(object)
#define MB_ALLOC(n) test_alloc(n)
#define MB_FREE(p) test_free(p)
#endif
