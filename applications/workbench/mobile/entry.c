#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#ifdef SDL_PLATFORM_ANDROID
#include <jni.h>
#include <android/log.h>
#endif

int wb_run(int, char **);
unsigned msdl_editor(void);
void msdl_preedit(unsigned, const char *, size_t);
#ifdef SDL_PLATFORM_IOS
void wb_ios_start(void);
void wb_ios_stop(void);
#endif

#ifdef WB_CHECKS
/* No private user text in the diagnostic stream. */
static void record(const char *message) {
#ifdef SDL_PLATFORM_ANDROID
    __android_log_write(ANDROID_LOG_INFO,"MeoWorkbench",message);
#else
    char path[2048];
    int n = snprintf(path,sizeof path,"%s/Documents/workbench.log",getenv("HOME"));
    if (n < 0 || n >= sizeof path) abort();
    FILE *out = fopen(path,"a");
    if (!out) abort();
    fprintf(out,"%s\n",message);
    if (fclose(out)) abort();
#endif
}
static size_t blocks;
void *wb_allocate(size_t count, size_t size) {
    void *p = calloc(count,size);
    if (p) ++blocks;
    return p;
}
void wb_release(void *p) {
    if (!p) return;
    if (!blocks) abort();
    --blocks;
    free(p);
}
#endif

// Returning from SDL_main leaves UIKit running. Reopen a fresh session
// in the same main call instead of leaving an empty screen on iOS.
int64_t wb_restart(int64_t session) {
    // SDL_Quit resets hints along with the old event queue.
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS,"0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS,"0");
#ifdef WB_CHECKS
    if (session) {
        if (blocks || msdl_editor() || SDL_WasInit(SDL_INIT_VIDEO)) abort();
        record("restart native=0");
    }
#endif
#ifdef SDL_PLATFORM_IOS
#ifdef WB_CHECKS
    return session == 0;
#else
    return 1;
#endif
#else
    return 0;
#endif
}

void wb_observe(int64_t kind, int64_t page, int64_t bytes, int64_t count, int64_t payload) {
#ifdef WB_CHECKS
    if (kind && kind != 1 && kind != 14 && kind != 19) {
        char message[128];
        snprintf(message,sizeof message,"event=%d page=%d bytes=%d count=%d payload=%d",
                 (int)kind,(int)page,(int)bytes,(int)count,(int)payload);
        record(message);
    }
#endif
}

#ifdef SDL_PLATFORM_ANDROID
JNIEXPORT jint JNICALL Java_org_libsdl_app_WorkbenchActivity_editor(JNIEnv *env,jclass cls) {
    return (jint)msdl_editor();
}
JNIEXPORT void JNICALL Java_org_libsdl_app_WorkbenchActivity_marked(
        JNIEnv *env,jclass cls,jint ticket,jbyteArray value) {
    jsize n = (*env)->GetArrayLength(env,value);
    char text[128];
    if (n > (jsize)sizeof text) n = 0;
    (*env)->GetByteArrayRegion(env,value,0,n,(jbyte *)text);
    if (!(*env)->ExceptionCheck(env)) msdl_preedit((unsigned)ticket,text,(size_t)n);
}
#endif

int main(int argc, char **argv) {
#ifdef WB_CHECKS
    record("start");
#endif
#ifdef SDL_PLATFORM_IOS
    wb_ios_start();
#endif
    int status = wb_run(argc,argv);
#ifdef SDL_PLATFORM_IOS
    wb_ios_stop();
#endif
#ifdef WB_CHECKS
    if (status || blocks || msdl_editor() || SDL_WasInit(SDL_INIT_VIDEO)) abort();
    record("closed managed=0 native=0");
#endif
    return status;
}
