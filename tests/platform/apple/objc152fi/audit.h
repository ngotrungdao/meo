/* Instrumented author build only. */
void mi_event(const char *);
int mi_objects(void);
int mi_failure(const char *);
#define MB_FAIL(site) mi_failure(#site)
#define MB_EVENT(name) mi_event(#name)
