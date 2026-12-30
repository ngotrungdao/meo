#if defined(__cplusplus) && defined(_WIN32)
#define BRIDGE_API extern "C" __declspec(dllexport)
#elif defined(__cplusplus)
#define BRIDGE_API extern "C" __attribute__((visibility("default")))
#else
#define BRIDGE_API extern
#endif

BRIDGE_API int bridge_call(int);
BRIDGE_API int bridge_live(void);
