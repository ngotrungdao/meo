#include "package_plan.h"
#include <string.h>

int meo_package_plan_init(MeoPackagePlan *plan, const MeoPackageRequest *request,
                          const char *kind, const char *name) {
    if (!plan || !request || !kind || !name || !*name)
        return 0;
    if (request->update && (request->locked || request->offline ||
                            request->disabled_features))
        return 0;
    if (request->profile != MEO_BUILD_PROFILE_NORMAL &&
        request->profile != MEO_BUILD_PROFILE_DEBUG)
        return 0;
    *plan = (MeoPackagePlan){
        request->locked, request->offline, request->update,
        request->disabled_features, name, !strcmp(kind, "library"),
        request->profile
    };
    return 1;
}
