#include <stdint.h>

struct ScratchStream;
struct ScratchStream *scratch_open(void);
int scratch_close(struct ScratchStream *stream);
int64_t scratch_store(struct ScratchStream *stream, int64_t byte);
int64_t scratch_load(struct ScratchStream *stream);
