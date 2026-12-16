#ifndef VO4_WINDOWS_CLANG_STAGING_H
#define VO4_WINDOWS_CLANG_STAGING_H

#include <stddef.h>
#include <wchar.h>

typedef struct Vo4ClangStage Vo4ClangStage;

int vo4_clang_stage_create(Vo4ClangStage **result);
int vo4_clang_stage_create_in(const wchar_t *directory, Vo4ClangStage **result);
const wchar_t *vo4_clang_stage_path(const Vo4ClangStage *stage);
int vo4_clang_stage_is_published(const Vo4ClangStage *stage);
int vo4_clang_stage_publish(Vo4ClangStage *stage, const wchar_t *name,
                            const wchar_t *const *files, size_t count);
int vo4_clang_stage_release(Vo4ClangStage *stage);

#endif
