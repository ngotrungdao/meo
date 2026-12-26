#ifndef MEO_DEBUG_VIEW_H
#define MEO_DEBUG_VIEW_H

#include <stddef.h>

typedef struct MeoDebugView MeoDebugView;
typedef int (*MeoDebugViewWriter)(void *context, const char *body, size_t length);

/* Load the sidecar used for presentation. MEO_DEBUG_RAW_C disables the
   translator and forwards raw C names/locals. */
MeoDebugView *meo_debug_view_create(const char *map_path, char *error, size_t error_capacity);
void meo_debug_view_hide_runner(MeoDebugView *view);
void meo_debug_view_destroy(MeoDebugView *view);
/* Host resolver returns a newly allocated absolute path, or NULL. */
void meo_debug_view_set_resolver(MeoDebugView *view, char *(*resolve)(const char *));
void meo_debug_view_set_writer(MeoDebugView *view, MeoDebugViewWriter writer,
                               void *context);

/* Translate one adapter-to-client DAP message. Returns 1 when rewritten,
   0 for an unchanged pass-through, and -1 on malformed JSON. */
int meo_debug_view_translate(MeoDebugView *view, const char *body, size_t length,
                             char **rewritten, size_t *rewritten_length,
                             char *error, size_t error_capacity);
/* Observe client request arguments (currently scopes.frameId) so variables
   for the selected frame use that frame's sidecar function. */
void meo_debug_view_observe_request(MeoDebugView *view, const char *body, size_t length);
int meo_debug_view_sync_exception_hook(MeoDebugView *view, char *error,
                                       size_t error_capacity);
/* Redirect a step request over a throw/rethrow to a temporary handler
   breakpoint. Returns 2 for deferred resume, 0 unchanged, -1
   on an internal error. */
int meo_debug_view_redirect_step_request(MeoDebugView *view, const char *body,
                                         size_t length, char **rewritten,
                                         size_t *rewritten_length,
                                         char *error, size_t error_capacity);
int meo_debug_view_rewrite_set_breakpoints(MeoDebugView *view, const char *body,
                                           size_t length, char **rewritten,
                                           size_t *rewritten_length,
                                           char *error, size_t error_capacity);
int meo_debug_view_rewrite_set_breakpoints_path(
    MeoDebugView *view, const char *body, size_t length, char **rewritten,
    size_t *rewritten_length, char *error, size_t error_capacity);
int meo_debug_view_rewrite_evaluate_request(
    MeoDebugView *view, const char *body, size_t length, char **rewritten,
    size_t *rewritten_length, char *error, size_t error_capacity);
int meo_debug_view_redirect_exception_info(MeoDebugView *view, const char *body,
                                           size_t length, char **rewritten,
                                           size_t *rewritten_length,
                                           char *error, size_t error_capacity);

#endif
