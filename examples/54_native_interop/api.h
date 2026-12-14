#include <stddef.h>

size_t sample_length(const char *text);
void sample_fill(void *data, size_t length);
size_t sample_sum(const void *data, size_t length);
void *sample_no_handle(void);
void *sample_borrowed(void);
int sample_inspect(void *pointer);
void *sample_open(int value);
void sample_close(void *handle);
int sample_read(void *handle);
int sample_active(void);
