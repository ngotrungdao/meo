#ifndef MEO_NAME_VISIBILITY_H
#define MEO_NAME_VISIBILITY_H

/* Syntax only. Scope, inherited access and rename exclusions are separate. */
static inline int meo_private_name(const char *name) {
    return name[0] == '_';
}

#endif
