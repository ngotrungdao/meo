#include "package_plan.h"
#include "package_manifest.h"
#include <string.h>
#include <stdio.h>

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
        request->disabled_features, name, meo_package_kind_is_dependency(kind), !strcmp(kind, "package"),
        request->profile
    };
    return 1;
}

int meo_package_plan_artifact(const MeoPackagePlan *plan, int source_artifact) {
    if (!plan) {
        return 0;
    }
    if (plan->source_package) {
        fprintf(stderr, "source package %s has no standalone artifact; build a consuming application (for example, example/)\n", plan->output_name);
        return 0;
    }
    if (plan->profile == MEO_BUILD_PROFILE_DEBUG && plan->library_build && !source_artifact) {
        fputs("debug profile requires an application package\n", stderr);
        return 0;
    }
    return 1;
}
