#include <stdint.h>
#include "../../../../interop/resources/permanent_fields/provider.h"
void queues(int64_t senders, int64_t receivers, int64_t accepted, int64_t completed);
int64_t children_left(void);
void copy_stage(int64_t stage);
