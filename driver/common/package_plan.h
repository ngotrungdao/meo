#ifndef VO4_PACKAGE_PLAN_H
#define VO4_PACKAGE_PLAN_H

/* Host-independent package build decisions. The hosts keep ownership of
   paths, locks, processes and temporary files. */
typedef struct {
    int locked, offline, update;
    unsigned disabled_features;
} Vo4PackageRequest;

typedef struct {
    int locked, offline, update;
    unsigned disabled_features;
    const char *output_name;
    int library_build;
} Vo4PackagePlan;

int vo4_package_plan_init(Vo4PackagePlan *plan, const Vo4PackageRequest *request,
                          const char *kind, const char *name);

#endif
