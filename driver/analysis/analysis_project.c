#include "analysis_project.h"
#include "analysis_service.h"
#include "../common/package_build_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct MeoAnalysisProject {
    Graph graph;
    Package *package;
    char *root_utf8;
};

typedef struct OwnedSourceArray {
    MeoSource *items;
    struct OwnedSourceArray *next;
} OwnedSourceArray;

typedef struct {
    MeoAnalysisProject *project;
    MeoAnalysisContext *analysis;
    OwnedSourceArray *owned;
} ProjectQuery;

static void set_error(char *error, size_t capacity, const char *message) {
    if (error && capacity)
        snprintf(error, capacity, "%s", message);
}

static void free_owned_sources(ProjectQuery *query) {
    OwnedSourceArray *owned = query->owned;
    query->owned = NULL;
    while (owned) {
        OwnedSourceArray *next = owned->next;
        free(owned->items);
        free(owned);
        owned = next;
    }
}

static int wrap_sources(ProjectQuery *query, const MeoSource *sources,
                        size_t count, const MeoSource **wrapped_out) {
    MeoSource *copy = count ? calloc(count, sizeof(*copy)) : NULL;
    if (count && !copy)
        return 0;
    for (size_t i = 0; i < count; ++i) {
        copy[i] = sources[i];
        const char *override = meo_analysis_override_text(
            query->analysis, sources[i].path);
        if (override)
            copy[i].text = override;
    }
    OwnedSourceArray *owned = calloc(1, sizeof(*owned));
    if (!owned) {
        free(copy);
        return 0;
    }
    owned->items = copy;
    owned->next = query->owned;
    query->owned = owned;
    *wrapped_out = copy;
    return 1;
}

static const void *project_resolve(void *context, const void *requester,
                                   const char *module) {
    ProjectQuery *query = context;
    return package_resolve_module(&query->project->graph, requester, module);
}

static int project_load_module(void *context, const void *owner,
                               const char *module, const MeoSource **files,
                               size_t *count) {
    ProjectQuery *query = context;
    const MeoSource *loaded = NULL;
    size_t loaded_count = 0;
    if (!package_load_module(&query->project->graph, owner, module,
                             &loaded, &loaded_count))
        return 0;
    if (!wrap_sources(query, loaded, loaded_count, files))
        return 0;
    *count = loaded_count;
    return 1;
}

static const char *project_readiness(void *context, const void *owner,
                                     const char *module) {
    ProjectQuery *query = context;
    return package_readiness(&query->project->graph, owner, module);
}

static const void *project_inline_provider(const void *owner, const char *symbol,
                                           const char **name) {
    return package_inline_provider(owner, symbol, name);
}

static int project_load_source(void *context, const void *owner,
                               const char *module, const char **source,
                               MeoMarkLinked mark_linked, void *binding,
                               MeoUsesSymbol uses) {
    ProjectQuery *query = context;
    return package_load_source(&query->project->graph, owner, module, source,
                               mark_linked, binding, uses);
}

static int project_load_default_binding(void *context, const char *receiver,
                                        const char *method, MeoSource *source,
                                        const void **owner_out) {
    ProjectQuery *query = context;
    return package_load_default_binding(&query->project->graph, receiver,
                                        method, source, owner_out);
}

MeoAnalysisProject *meo_analysis_project_open(const char *root_utf8,
                                              char *error, size_t error_capacity) {
    if (error && error_capacity)
        error[0] = '\0';
    if (!root_utf8 || !*root_utf8) {
        set_error(error, error_capacity, "missing project root");
        return NULL;
    }
    PackagePath *input = package_path_from_utf8(root_utf8);
    PackagePath *root = input ? package_canonical(input, 1) : NULL;
    free(input);
    if (!root) {
        set_error(error, error_capacity, "cannot access project directory");
        return NULL;
    }
    MeoAnalysisProject *project = calloc(1, sizeof(*project));
    if (!project) {
        free(root);
        set_error(error, error_capacity, "cannot allocate analysis project");
        return NULL;
    }
    project->package = package_prepare_build(&project->graph, root, 0, 0, 0);
    project->root_utf8 = package_path_to_utf8(root);
    free(root);
    if (!project->package || !project->root_utf8) {
        if (!error || !error[0])
            set_error(error, error_capacity, "cannot load analysis project");
        meo_analysis_project_destroy(project);
        return NULL;
    }
    return project;
}

void meo_analysis_project_destroy(MeoAnalysisProject *project) {
    if (!project)
        return;
    package_free_graph(&project->graph);
    free(project->root_utf8);
    free(project);
}

const char *meo_analysis_project_root(const MeoAnalysisProject *project) {
    return project ? project->root_utf8 : NULL;
}

static int analyze_project_sources(MeoAnalysisService *service,
                                   MeoAnalysisProject *project,
                                   const MeoSource *entry, size_t entry_count,
                                   MeoAnalysisSnapshot **snapshot_out,
                                   char *error, size_t error_capacity,
                                   int allow_non_entry_main) {
    if (!snapshot_out)
        return 0;
    *snapshot_out = NULL;
    if (!service || !project) {
        set_error(error, error_capacity, "analysis project is not open");
        return 0;
    }
    ProjectQuery query = {
        .project = project,
        .analysis = meo_analysis_service_context(service),
        .owned = NULL,
    };
    const MeoSource *wrapped = NULL;
    if (!wrap_sources(&query, entry, entry_count, &wrapped)) {
        free_owned_sources(&query);
        set_error(error, error_capacity, "cannot allocate analysis sources");
        return 0;
    }
    MeoAnalysisQuery analysis = {
        .sources = wrapped,
        .count = entry_count,
        .entry_package = project->package,
        .resolve_package = project_resolve,
        .load_module = project_load_module,
        .package_context = &query,
        .readiness = project_readiness,
        .inline_provider = project_inline_provider,
        .load_source = project_load_source,
        .load_default_binding = project_load_default_binding,
        .allow_non_entry_main = allow_non_entry_main,
    };
    MeoAnalysisResult result = {0};
    int decided = meo_analysis_analyze_query(
        query.analysis, &analysis, &result);
    free_owned_sources(&query);
    if (!decided) {
        meo_analysis_result_destroy(&result);
        set_error(error, error_capacity, "analysis did not produce a decision");
        return 0;
    }
    MeoAnalysisSnapshot *snapshot = meo_analysis_snapshot_adopt(&result);
    if (!snapshot) {
        meo_analysis_result_destroy(&result);
        set_error(error, error_capacity, "cannot allocate analysis snapshot");
        return 0;
    }
    *snapshot_out = snapshot;
    return 1;
}

int meo_analysis_service_analyze_project(MeoAnalysisService *service,
                                         MeoAnalysisProject *project,
                                         MeoAnalysisSnapshot **snapshot_out,
                                         char *error, size_t error_capacity) {
    if (!snapshot_out)
        return 0;
    *snapshot_out = NULL;
    if (!service || !project) {
        set_error(error, error_capacity, "analysis project is not open");
        return 0;
    }
    const MeoSource *entry = NULL;
    size_t entry_count = 0;
    if (!package_entry_sources(&project->graph, project->package,
                               &entry, &entry_count)) {
        set_error(error, error_capacity,
                  "cannot load project entry sources");
        return 0;
    }
    return analyze_project_sources(service, project, entry, entry_count,
                                   snapshot_out, error, error_capacity, 0);
}

int meo_analysis_project_analyze_sources(MeoAnalysisService *service,
                                         MeoAnalysisProject *project,
                                         const MeoSource *sources, size_t count,
                                         MeoAnalysisSnapshot **snapshot_out,
                                         char *error, size_t error_capacity,
                                         int allow_non_entry_main) {
    if (!sources && count) {
        if (snapshot_out) *snapshot_out = NULL;
        set_error(error, error_capacity, "analysis sources are missing");
        return 0;
    }
    return analyze_project_sources(service, project, sources, count,
                                   snapshot_out, error, error_capacity,
                                   allow_non_entry_main);
}
