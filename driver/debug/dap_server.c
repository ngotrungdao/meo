#include "dap_server.h"
#include "dap_forward.h"
#include "dap_message.h"
#include <stdlib.h>

int meo_dap_server_pump(FILE *client_input, MeoDebugViewWriter send,
                        void *send_context,
                        const MeoDebugPlan *plan, MeoDebugView *view,
                        char *error, size_t error_capacity) {
    if (error && error_capacity)
        error[0] = '\0';
    for (;;) {
        MeoDapMessage message = {0};
        int status = meo_dap_read_message(client_input, &message, error, error_capacity);
        if (status == 0)
            return 1;
        if (status < 0)
            return 0;
        meo_debug_view_observe_request(view, message.body, message.length);
        int hook_changed = meo_debug_view_sync_exception_hook(view, error,
                                                               error_capacity);
        if (hook_changed < 0) {
            meo_dap_message_dispose(&message);
            return 0;
        }
        char *rewritten = NULL;
        size_t rewritten_length = 0;
        int redirected = meo_debug_view_redirect_step_request(
            view, message.body, message.length, &rewritten, &rewritten_length,
            error, error_capacity);
        if (redirected < 0) {
            meo_dap_message_dispose(&message);
            return 0;
        }
        if (redirected == 2) {
            meo_dap_message_dispose(&message);
            continue;
        }
        if (redirected) {
            int written = send(send_context, rewritten, rewritten_length);
            free(rewritten);
            meo_dap_message_dispose(&message);
            if (!written) {
                if (error && error_capacity)
                    snprintf(error, error_capacity,
                             "could not forward a DAP message to the adapter");
                return 0;
            }
            continue;
        }
        char *exception_info_rewritten = NULL;
        size_t exception_info_rewritten_length = 0;
        int exception_info_redirected = meo_debug_view_redirect_exception_info(
            view, message.body, message.length, &exception_info_rewritten,
            &exception_info_rewritten_length, error, error_capacity);
        if (exception_info_redirected < 0) {
            meo_dap_message_dispose(&message);
            return 0;
        }
        if (exception_info_redirected) {
            int written = send(send_context, exception_info_rewritten,
                               exception_info_rewritten_length);
            free(exception_info_rewritten);
            meo_dap_message_dispose(&message);
            if (!written) {
                if (error && error_capacity)
                    snprintf(error, error_capacity,
                             "could not forward a DAP message to the adapter");
                return 0;
            }
            continue;
        }
        char *breakpoint_rewritten = NULL;
        size_t breakpoint_rewritten_length = 0;
        int breakpoint_redirected = meo_debug_view_rewrite_set_breakpoints_path(
            view, message.body, message.length, &breakpoint_rewritten,
            &breakpoint_rewritten_length, error, error_capacity);
        if (breakpoint_redirected < 0) {
            meo_dap_message_dispose(&message);
            return 0;
        }
        if (breakpoint_redirected) {
            int written = send(send_context, breakpoint_rewritten,
                               breakpoint_rewritten_length);
            free(breakpoint_rewritten);
            meo_dap_message_dispose(&message);
            if (!written) {
                if (error && error_capacity)
                    snprintf(error, error_capacity,
                             "could not forward a DAP message to the adapter");
                return 0;
            }
            continue;
        }
        char *evaluate_rewritten = NULL;
        size_t evaluate_rewritten_length = 0;
        int evaluate_redirected = meo_debug_view_rewrite_evaluate_request(
            view, message.body, message.length, &evaluate_rewritten,
            &evaluate_rewritten_length, error, error_capacity);
        if (evaluate_redirected < 0) {
            meo_dap_message_dispose(&message);
            return 0;
        }
        if (evaluate_redirected) {
            int written = send(send_context, evaluate_rewritten,
                               evaluate_rewritten_length);
            free(evaluate_rewritten);
            meo_dap_message_dispose(&message);
            if (!written) {
                if (error && error_capacity)
                    snprintf(error, error_capacity,
                             "could not forward a DAP message to the adapter");
                return 0;
            }
            continue;
        }
        int changed = meo_dap_forward_rewrite_launch(
            plan, message.body, message.length, &rewritten, &rewritten_length,
            error, error_capacity);
        if (changed < 0) {
            meo_dap_message_dispose(&message);
            return 0;
        }
        /* LLDB can wait for EOF after acknowledging disconnect. Finish
           the request stream while the response reader drains the reply. */
        int disconnect = changed == MEO_DAP_DISCONNECT;
        const char *body = changed == 1 ? rewritten : message.body;
        size_t length = changed == 1 ? rewritten_length : message.length;
        int written = send(send_context, body, length);
        free(rewritten);
        meo_dap_message_dispose(&message);
        if (!written) {
            if (error && error_capacity)
                snprintf(error, error_capacity, "could not forward a DAP message to the adapter");
            return 0;
        }
        if (disconnect) return 1;
    }
}
