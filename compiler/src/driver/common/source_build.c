#include "source_build.h"

int driver_run_source_build(const Vo4SourceBuild *build) {
    if (!vo4_generate_native_project_with_options(build->sources, build->count, build->generated,
            !build->emit_only, build->load_module, build->module_context, build->declarations,
            build->symbols, build->validate_native, build->native_context, build->disabled_features))
        return 0;
    if (!build->save_generated(build->output_context, build->generated))
        return 0;
    return build->emit_only || build->build_executable(build->output_context);
}
