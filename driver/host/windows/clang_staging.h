#ifndef MEO_WINDOWS_CLANG_STAGING_H
#define MEO_WINDOWS_CLANG_STAGING_H

#include <stddef.h>
#include <wchar.h>

typedef struct MeoClangStage MeoClangStage;

int meo_clang_stage_create(MeoClangStage **result);
int meo_clang_stage_create_in(const wchar_t *directory, MeoClangStage **result);
const wchar_t *meo_clang_stage_path(const MeoClangStage *stage);
int meo_clang_stage_is_published(const MeoClangStage *stage);
int meo_clang_stage_publish(MeoClangStage *stage, const wchar_t *name,
                            const wchar_t *const *files, size_t count);
int meo_clang_stage_release(MeoClangStage *stage);

#endif
