#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#elif !defined(_WIN32)
#define _POSIX_C_SOURCE 200809L
#endif
#define packageLockOpen packageLockOpenImpl
#define packageLockDrop packageLockDropImpl
#include "../host/native/lock.h"
#undef packageLockOpen
#undef packageLockDrop
uint8_t *packageLockOpen(const void *path, int64_t length) { return packageLockOpenImpl(path,length); }
int32_t packageLockDrop(uint8_t *lock) { return packageLockDropImpl(lock); }
