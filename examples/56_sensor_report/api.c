#include "api.h"
#include <stdlib.h>

typedef struct {
    unsigned char readings[3];
} Sensor;

static int active;

void *sensor_open(void) {
    Sensor *sensor = malloc(sizeof(*sensor));
    if (!sensor)
        return NULL;
    sensor->readings[0] = 18;
    sensor->readings[1] = 24;
    sensor->readings[2] = 27;
    active++;
    return sensor;
}

void sensor_close(void *sensor) {
    free(sensor);
    active--;
}

size_t sensor_read(void *sensor, void *data, size_t capacity) {
    const Sensor *source = sensor;
    unsigned char *destination = data;
    size_t count = capacity < 3 ? capacity : 3;
    for (size_t i = 0; i < count; i++)
        destination[i] = source->readings[i];
    return count;
}

int sensor_active(void) {
    return active;
}
