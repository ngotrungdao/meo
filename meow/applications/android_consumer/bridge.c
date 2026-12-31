#include <jni.h>
#include <string.h>
#include "shared.h"

JNIEXPORT jbyteArray JNICALL Java_org_meo_shared_Bridge_reportBytes(
        JNIEnv *env, jclass type, jbyteArray input) {
    (void)type;
    meo_context *ctx = NULL;
    meo_buffer result = {0};
    jbyteArray output = NULL;
    unsigned char bytes[256];
    meo_status status = MEO_INVALID_ARGUMENT;
    if (!input) goto done;
    jsize length = (*env)->GetArrayLength(env, input);
    if (length < 0 || length > (jsize)sizeof bytes) goto done;
    (*env)->GetByteArrayRegion(env, input, 0, length, (jbyte *)bytes);
    if ((*env)->ExceptionCheck(env)) return NULL;
    if (!meo_abi_compatible(meo_p6_shared_abi_version(), meo_p6_shared_ABI_VERSION)) {
        status = MEO_FAILED;
        goto done;
    }
    status = meo_p6_shared_context_create(&ctx);
    if (status != MEO_OK) goto done;
    int64_t sequence = 0;
    if (meo_p6_shared_next(ctx, &sequence) != MEO_OK || sequence != 1) {
        status = MEO_FAILED;
        goto done;
    }
    status = meo_p6_shared_report(ctx, bytes, length, &result);
    if (status == MEO_EXCEPTION) {
        meo_error error;
        if (result.data || result.length || meo_p6_shared_last_error(ctx, &error) != MEO_OK ||
            !error.name || !strstr(error.name, "InvalidRecord") ||
            !error.path || !strstr(error.path, "api.meo") || error.line <= 0)
            status = MEO_FAILED;
    }
    if (status != MEO_OK) goto done;
    if (result.length > 512) { status = MEO_FAILED; goto done; }
    output = (*env)->NewByteArray(env, (jsize)result.length);
    if (output) (*env)->SetByteArrayRegion(env, output, 0, (jsize)result.length,
                                          (const jbyte *)result.data);
done:
    if (result.data && meo_p6_shared_buffer_release(&result) != MEO_OK) status = MEO_FAILED;
    if (ctx && meo_p6_shared_context_destroy(ctx) != MEO_OK) status = MEO_FAILED;
    if ((*env)->ExceptionCheck(env)) return NULL;
    if (status != MEO_OK || !output) {
        int invalid = status == MEO_EXCEPTION || status == MEO_INVALID_ARGUMENT;
        jclass cls = (*env)->FindClass(env, invalid ? "java/lang/IllegalArgumentException"
                                                  : "java/lang/IllegalStateException");
        if (cls) (*env)->ThrowNew(env, cls, invalid ? "Invalid record" : "Meo bridge failed");
        return NULL;
    }
    return output;
}
