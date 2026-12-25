#include "dap_server.h"
#include "dap_forward.h"
#include "dap_message.h"
#include <stdlib.h>

int vo4_dap_server_pump(FILE *client_input, Vo4DebugViewWriter send,
                        void *send_context,
                        const Vo4DebugPlan *plan, Vo4DebugView *view,
                        char *error, size_t error_capacity) {
    if (error && error_capacity)
        error[0] = '\0';
    for (;;) {
        Vo4DapMessage message = {0};
        int status = vo4_dap_read_message(client_input, &message, error, error_capacity);
        if (status == 0)
            return 1;
        if (status < 0)
            return 0;
        vo4_debug_view_observe_request(view, message.body, message.length);
        char *rewritten = NULL;
        size_t rewritten_length = 0;
        int redirected = vo4_debug_view_redirect_step_request(
            view, message.body, message.length, &rewritten, &rewritten_length,
            error, error_capacity);
        if (redirected < 0) {
            vo4_dap_message_dispose(&message);
            return 0;
        }
        if (redirected) {
            int written = send(send_context, rewritten, rewritten_length);
            free(rewritten);
            vo4_dap_message_dispose(&message);
            if (!written) {
                if (error && error_capacity)
                    snprintf(error, error_capacity,
                             "could not forward a DAP message to the adapter");
                return 0;
            }
            continue;
        }
        int changed = vo4_dap_forward_rewrite_launch(
            plan, message.body, message.length, &rewritten, &rewritten_length,
            error, error_capacity);
        if (changed < 0) {
            vo4_dap_message_dispose(&message);
            return 0;
        }
        const char *body = changed ? rewritten : message.body;
        size_t length = changed ? rewritten_length : message.length;
        int written = send(send_context, body, length);
        free(rewritten);
        vo4_dap_message_dispose(&message);
        if (!written) {
            if (error && error_capacity)
                snprintf(error, error_capacity, "could not forward a DAP message to the adapter");
            return 0;
        }
    }
}
