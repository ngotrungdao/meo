#ifndef VO4_STANDARD_PACKAGES_H
#define VO4_STANDARD_PACKAGES_H

#include <string.h>

/* Bump together with every installed manifest on an incompatible change. */
#define VO4_STDLIB_REVISION 45

/* Internal resolver result for an ordinary import that resolves to a
   catalog entry through a declared standard-library dependency. Route it
   through the qualified lookup before creating a module. */
extern const char standard_import_redirect;
extern const char standard_defaults[], standard_conversions[];
const char *standard_feature_gate(const char *name);

#endif
