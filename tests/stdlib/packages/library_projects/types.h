#include <stdint.h>
struct Plane;
struct Link;
struct Plane *plane_new(int64_t);
void plane_drop(struct Plane *);
float plane_get(const struct Plane *, int64_t);
void plane_set(struct Plane *, int64_t, float);
struct Link *link_new(void);
int link_begin(struct Link *);
int link_finish(struct Link *, int);
void link_drop(struct Link *);
int balanced(void);
int sqlite_rows(void *, int64_t);
