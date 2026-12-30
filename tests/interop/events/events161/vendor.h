#pragma once
struct Stream;
struct Notice {
    int slot, generation, code;
    unsigned int value;
    const char *text;
    int length;
    const unsigned char *raw;
};
typedef void (*Notify)(void *, const struct Notice *);
struct Stream *listen_events(Notify notify, void *context);
void detach_events(struct Stream *, void (*done)(void *), void *context);
int current_object(struct Stream *, int slot, int generation);
int command(int action);
int balance(void);
