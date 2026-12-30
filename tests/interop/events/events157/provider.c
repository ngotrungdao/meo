#include "vendor.h"
#include <stdlib.h>

struct Stream { Notify notify; void *user; int generation; };
static struct Stream source;
static int fail, starts, stops, acks;

static void send(int code) {
    char text[] = "borrow";
    struct Notice event = {7, source.generation, code, code * 10, text};
    if (!source.notify) abort();
    source.notify(source.user, &event);
    event.code = -1;
    event.value = -1;
    text[0] = 0;
}

struct Stream *listen_events(Notify notify, void *user) {
    if (source.notify) abort();
    source = (struct Stream){notify, user, 1};
    send(1);
    if (fail) {
        fail = 0;
        source = (struct Stream){0};
        return NULL;
    }
    ++starts;
    return &source;
}

void detach_events(struct Stream *stream, void (*done)(void *), void *context) {
    if (stream != &source || !source.notify || context != source.user) abort();
    ++stops;
    send(99); /* A final notification during disarm must be ignored. */
    source = (struct Stream){0};
    ++acks;
    done(context);
}

int current_object(struct Stream *stream, int slot, int generation) {
    if (!source.notify || stream != &source) abort();
    return slot == 7 && generation == source.generation;
}

int command(int action) {
    if (action == -1) { fail = 1; return 0; }
    if (action == -2) { ++source.generation; return 0; }
    send(action);
    return 0;
}

int balance(void) {
    return source.notify || starts != stops || stops != acks ? -1 : stops;
}
