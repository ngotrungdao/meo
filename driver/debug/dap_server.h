#ifndef MEO_DAP_SERVER_H
#define MEO_DAP_SERVER_H

#include "../common/debug_plan.h"
#include "debug_view.h"
#include <stddef.h>
#include <stdio.h>

/* Forward client requests to the LLDB DAP adapter stdin stream. Adapter
   responses go directly to the caller's inherited stdout. Returns 0 on EOF
   and 1 on failure; errors are written only to the supplied buffer. */
int meo_dap_server_pump(FILE *client_input, MeoDebugViewWriter send,
                        void *send_context,
                        const MeoDebugPlan *plan, MeoDebugView *view,
                        char *error, size_t error_capacity);

#endif
