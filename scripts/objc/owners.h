/* Private MRC support for generated bindings. The provider promises stable
   classes and method definitions, consuming init and ns_consumed even on
   exceptions, and ordinary, non-throwing retain/release and pool drainage.
   No Meo callbacks or delayed use of unowned borrows. */
#pragma once
#include <stdlib.h>
#include <string.h>
#include "dispatch.h"

/* Optional author instrumentation. Production cleanup never allocates. */
#ifndef MB_EVENT
#define MB_EVENT(name) ((void)0)
#endif
#ifndef MB_FAIL
#define MB_FAIL(site) 0
#endif
#ifndef MB_CLOSE_STATUS
#define MB_CLOSE_STATUS(object) 0
#endif
#ifndef MB_ALLOC
#define MB_ALLOC(size) malloc(size)
#define MB_FREE(p) free(p)
#endif

#ifdef __OBJC__
#include <objc/runtime.h>
#include <pthread.h>
#define MB_BEGIN MB_EVENT(pool_enter); @autoreleasepool { @try {
#define MB_END(failure) } @catch (...) { failure; } } MB_EVENT(pool_leave)
#define MB_CALL(message, control) (message)
#define MB_INSTANCE(object, type) (object_getClass(object) == objc_lookUpClass(#type))
#define MB_THREAD() pthread_main_np()
#define MB_RETAIN(object) [(object) retain]
#define MB_RELEASE(object) [(object) release]

static inline int mb_check(const char *type, const char *name, int instance, const char *encoding) {
    Class cls = objc_lookUpClass(type);
    if (!cls) return MD_CLASS;
    SEL selector = sel_registerName(name);
    Method method = instance ? class_getInstanceMethod(cls, selector) : class_getClassMethod(cls, selector);
    if (!method) return MD_MISSING;
    const char *actual = method_getTypeEncoding(method);
    return actual && !strcmp(actual, encoding) ? MD_OK : MD_SIGNATURE;
}
#else
/* Freestanding control selected explicitly by the author, never on Apple. */
#define MB_BEGIN MB_EVENT(pool_enter); {
#define MB_END(failure) } MB_EVENT(pool_leave)
#define MB_CALL(message, control) (control)
#define MB_INSTANCE(object, type) ((object) != NULL)
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static DWORD mb_entry;
__attribute__((constructor)) static void mb_init_entry(void) { mb_entry = GetCurrentThreadId(); }
#define MB_ENTRY() (mb_entry == GetCurrentThreadId())
#else
#include <pthread.h>
static pthread_t mb_entry;
__attribute__((constructor)) static void mb_init_entry(void) { mb_entry = pthread_self(); }
#define MB_ENTRY() pthread_equal(mb_entry, pthread_self())
#endif
#define MB_THREAD() MB_ENTRY()
#define MB_RETAIN(object) mc_retain(object)
#define MB_RELEASE(object) mc_release(object)
#define mb_check(type, name, instance, encoding) MD_OK
#endif

#define MB_DROP(object) do { MB_EVENT(release); MB_RELEASE(object); } while (0)

static inline void *mb_prepare(size_t size) {
    void *box = MB_FAIL(prepare) ? NULL : MB_ALLOC(size);
    if (box) MB_EVENT(owner_open);
    return box;
}

static inline void mb_retire(void *box) {
    MB_EVENT(owner_close);
    MB_FREE(box);
}
