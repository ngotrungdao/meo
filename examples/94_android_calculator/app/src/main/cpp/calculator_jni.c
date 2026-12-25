#include <jni.h>
#include <inttypes.h>
#include <stdio.h>
#include "calculator.h"

JNIEXPORT jstring JNICALL
Java_org_meo_calculator_MainActivity_runCalculator(JNIEnv *env, jclass type) {
    (void)type;
    char message[1024] = "Meo library operation failed";
    meo_context *context = NULL;
    int64_t value = 0;
    if (!meo_abi_compatible(meo_p10_calculator_abi_version(), meo_p10_calculator_ABI_VERSION))
        return (*env)->NewStringUTF(env, "Incompatible Meo ABI");
    meo_status status = meo_p10_calculator_context_create(&context);
    if (status == MEO_OK) {
        status = meo_p10_calculator_add(context, 19, 23, &value);
        if (status == MEO_OK) {
            snprintf(message, sizeof(message), "Meo says %" PRId64, value);
        } else if (status == MEO_EXCEPTION) {
            size_t required;
            if (meo_p10_calculator_last_error_message(context, message, sizeof(message), &required) != MEO_OK)
                snprintf(message, sizeof(message), "Meo exception (message unavailable)");
        }
        if (meo_p10_calculator_context_destroy(context) != MEO_OK)
            snprintf(message, sizeof(message), "Meo context cleanup failed");
    }
    return (*env)->NewStringUTF(env, message);
}
