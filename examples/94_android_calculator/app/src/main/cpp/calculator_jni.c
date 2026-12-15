#include <jni.h>
#include <inttypes.h>
#include <stdio.h>
#include "calculator.h"

JNIEXPORT jstring JNICALL
Java_org_vo4_calculator_MainActivity_runCalculator(JNIEnv *env, jclass type) {
    (void)type;
    char message[1024] = "Vo4 library operation failed";
    vo4_context *context = NULL;
    int64_t value = 0;
    if (!vo4_abi_compatible(vo4_p10_calculator_abi_version(), vo4_p10_calculator_ABI_VERSION))
        return (*env)->NewStringUTF(env, "Incompatible Vo4 ABI");
    vo4_status status = vo4_p10_calculator_context_create(&context);
    if (status == VO4_OK) {
        status = vo4_p10_calculator_add(context, 19, 23, &value);
        if (status == VO4_OK) {
            snprintf(message, sizeof(message), "Vo4 says %" PRId64, value);
        } else if (status == VO4_EXCEPTION) {
            size_t required;
            if (vo4_p10_calculator_last_error_message(context, message, sizeof(message), &required) != VO4_OK)
                snprintf(message, sizeof(message), "Vo4 exception (message unavailable)");
        }
        if (vo4_p10_calculator_context_destroy(context) != VO4_OK)
            snprintf(message, sizeof(message), "Vo4 context cleanup failed");
    }
    return (*env)->NewStringUTF(env, message);
}
