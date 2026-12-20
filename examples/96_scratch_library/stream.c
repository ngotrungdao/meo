#include "stream.h"
#include <stdio.h>

#include <stdlib.h>

struct ScratchStream { FILE *file; };

struct ScratchStream *scratch_open(void) {
    struct ScratchStream *stream = malloc(sizeof(*stream));
    if (!stream) return NULL;
    stream->file = tmpfile();
    if (!stream->file) { free(stream); return NULL; }
    return stream;
}
int scratch_close(struct ScratchStream *stream) {
    int status = fclose(stream->file);
    free(stream);
    return status;
}

int64_t scratch_store(struct ScratchStream *stream, int64_t byte) {
    FILE *file = stream->file;
    if (byte < 0 || byte > 255 || fputc((int)byte, file) == EOF) return -1;
    return fseek(file, 0, SEEK_SET);
}

int64_t scratch_load(struct ScratchStream *stream) {
    return fgetc(stream->file);
}
