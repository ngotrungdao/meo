#include <stddef.h>

void *sensor_open(void);
void sensor_close(void *sensor);
size_t sensor_read(void *sensor, void *data, size_t capacity);
int sensor_active(void);
