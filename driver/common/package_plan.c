#include "package_plan.h"
#include <string.h>

int vo4_package_plan_init(Vo4PackagePlan *plan, const Vo4PackageRequest *request,
                          const char *kind, const char *name) {
    if (!plan || !request || !kind || !name || !*name)
        return 0;
    if (request->update && (request->locked || request->offline ||
                            request->disabled_features))
        return 0;
    if (request->profile != VO4_BUILD_PROFILE_NORMAL &&
        request->profile != VO4_BUILD_PROFILE_DEBUG)
        return 0;
    *plan = (Vo4PackagePlan){
        request->locked, request->offline, request->update,
        request->disabled_features, name, !strcmp(kind, "library"),
        request->profile
    };
    return 1;
}
