#include <stdint.h>
uint8_t *meowLockOpen(const void *, int64_t);
uint8_t *meowLockShare(const void *, int64_t);
int64_t meowRunInherited(const void *, int64_t, int64_t);
int64_t meowRunConfigured(const void *, int64_t, int64_t, const void *, int64_t, int64_t);
void meowLockDrop(uint8_t *);
int64_t meowHostText(void *, int64_t);

int64_t meowMakeExecutable(const void *, int64_t);
