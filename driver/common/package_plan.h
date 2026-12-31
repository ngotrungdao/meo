#ifndef MEO_PACKAGE_PLAN_H
#define MEO_PACKAGE_PLAN_H

/* Host-independent package build decisions. The hosts keep ownership of
   paths, locks, processes and temporary files. */
typedef enum {
    MEO_BUILD_PROFILE_NORMAL = 0,
    MEO_BUILD_PROFILE_DEBUG = 1
} MeoBuildProfile;

typedef struct {
    int locked, offline, update;
    unsigned disabled_features;
    MeoBuildProfile profile;
} MeoPackageRequest;

typedef struct {
    int locked, offline, update;
    unsigned disabled_features;
    const char *output_name;
    int library_build;
    int source_package;
    MeoBuildProfile profile;
} MeoPackagePlan;

int meo_package_plan_init(MeoPackagePlan *plan, const MeoPackageRequest *request,
                          const char *kind, const char *name);
/* One owner for artifact/profile compatibility on every host. */
int meo_package_plan_artifact(const MeoPackagePlan *plan, int source_artifact);

#endif
