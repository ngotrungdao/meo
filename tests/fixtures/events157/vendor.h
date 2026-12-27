#ifndef TEST_EVENT_VENDOR
#define TEST_EVENT_VENDOR

struct Stream;
struct Notice { int slot, generation, code, value; const char *temporary; };
typedef void (*Notify)(void *, const struct Notice *);
struct Stream *listen_events(Notify receive, void *context);
void detach_events(struct Stream *stream, void (*done)(void *), void *context);
int current_object(struct Stream *stream, int slot, int generation);

int command(int action);
int balance(void);
#endif
