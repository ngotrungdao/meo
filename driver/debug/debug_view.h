#ifndef VO4_DEBUG_VIEW_H
#define VO4_DEBUG_VIEW_H

#include <stddef.h>

typedef struct Vo4DebugView Vo4DebugView;
typedef int (*Vo4DebugViewWriter)(void *context, const char *body, size_t length);

/* Load the sidecar used for presentation. VO4_DEBUG_RAW_C disables the
   translator and forwards raw C names/locals. */
Vo4DebugView *vo4_debug_view_create(const char *map_path, char *error, size_t error_capacity);
void vo4_debug_view_destroy(Vo4DebugView *view);
void vo4_debug_view_set_writer(Vo4DebugView *view, Vo4DebugViewWriter writer,
                               void *context);

/* Translate one adapter-to-client DAP message. Returns 1 when rewritten,
   0 for an unchanged pass-through, and -1 on malformed JSON. */
int vo4_debug_view_translate(Vo4DebugView *view, const char *body, size_t length,
                             char **rewritten, size_t *rewritten_length,
                             char *error, size_t error_capacity);
/* Observe client request arguments (currently scopes.frameId) so variables
   for the selected frame use that frame's sidecar function. */
void vo4_debug_view_observe_request(Vo4DebugView *view, const char *body, size_t length);
int vo4_debug_view_sync_exception_hook(Vo4DebugView *view, char *error,
                                       size_t error_capacity);
/* Redirect a step request over a throw/rethrow to a temporary handler
   breakpoint. Returns 1 with a rewritten continue request, 0 unchanged, -1
   on an internal error. */
int vo4_debug_view_redirect_step_request(Vo4DebugView *view, const char *body,
                                         size_t length, char **rewritten,
                                         size_t *rewritten_length,
                                         char *error, size_t error_capacity);
int vo4_debug_view_rewrite_set_breakpoints(Vo4DebugView *view, const char *body,
                                           size_t length, char **rewritten,
                                           size_t *rewritten_length,
                                           char *error, size_t error_capacity);
int vo4_debug_view_redirect_exception_info(Vo4DebugView *view, const char *body,
                                           size_t length, char **rewritten,
                                           size_t *rewritten_length,
                                           char *error, size_t error_capacity);

#endif
