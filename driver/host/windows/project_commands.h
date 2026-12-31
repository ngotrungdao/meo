#ifndef MEO_PROJECT_COMMANDS_WINDOWS_H
#define MEO_PROJECT_COMMANDS_WINDOWS_H

int meo_windows_info(int argc, wchar_t **argv);
int driver_windows_package_command(int argc, wchar_t **argv);
int driver_windows_create_command(int argc, wchar_t **argv);
int driver_windows_run_command(int argc, wchar_t **argv);
struct MeoPackageBuildOverride;
int meo_windows_test_build(const struct MeoPackageBuildOverride *override);

#endif
