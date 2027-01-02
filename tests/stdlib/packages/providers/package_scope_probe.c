#include "compiler.h"
#include <stdio.h>
#include <string.h>

static int app, first, second;
static int missing_import;
static const MeoSource entry[] = {
    {"app\\main.meo", "module app; import a; import b; import std; import console; "
     "import builtin.console as terminal; import builtin.net; import builtin.native; "
     "import builtin.filesystem; import builtin.process; "
     "void main() { process.setExitCode(1); "
     "own filesystem.FileInfo infoOwner = new filesystem.FileInfo(); "
     "filesystem.info(\".\", &infoOwner); "
     "if (infoOwner.kindValue != filesystem.PathKind.Directory) { return; } "
     "try { filesystem.readText(\"\"); return; } catch (filesystem.FileError fileError) {} "
     "try { process.setExitCode(-1); } catch (process.ProcessError errorValue) { "
     "if (process.argumentAt(-1) == null) { process.setExitCode(0); } } "
     "terminal.print(a.value() + b.value() + std.zero() + console.zero() + process.argumentCount()); }"}
};
static const MeoSource local_std[] = {
    {"std\\main.meo", "module std; public int64 zero() { return 0; }"}
};
static const MeoSource local_console[] = {
    {"console\\main.meo", "module console; public int64 zero() { return 0; }"}
};
static const MeoSource a[] = {
    {"a\\main.meo", "module a; import helpers; public int64 value() { return helpers.number(); }"}
};
static const MeoSource b[] = {
    {"b\\main.meo", "module b; import helpers; public int64 value() { return helpers.number(); }"}
};
static const MeoSource helpers_a[] = {
    {"helpers\\first.meo", "module helpers; class Point { int64 xValue; constructor(int64 xValue) { this.xValue = xValue; } } enum Status { Ready } "
     "public int64 number() { own Point pointOwner = new Point(40); Status? statusValue = Status.Ready; "
     "if (statusValue == Status.Ready) { return pointOwner.xValue; } return 0; }"}
};
static const MeoSource helpers_b[] = {
    {"helpers\\second.meo", "module helpers; class Point { int64 xValue; constructor(int64 xValue) { this.xValue = xValue; } } enum Status { Ready } "
     "public int64 number() { own Point pointOwner = new Point(2); Status? statusValue = Status.Ready; "
     "if (statusValue == Status.Ready) { return pointOwner.xValue; } return 0; }"}
};

static const void *resolve(void *context, const void *requester, const char *name) {
    (void)context;
    if (requester == &app && (!strcmp(name, "std") || !strcmp(name, "console")))
        return &app;
    if (requester == &app && !strcmp(name, "a"))
        return &first;
    if (requester == &app && !strcmp(name, "b"))
        return missing_import ? NULL : &second;
    if ((requester == &first || requester == &second) && !strcmp(name, "helpers"))
        return requester;
    return NULL;
}

static int load(void *context, const void *package, const char *name,
                const MeoSource **sources, size_t *count) {
    (void)context;
    if (package == &app && !strcmp(name, "app"))
        *sources = entry;
    else if (package == &app && !strcmp(name, "std"))
        *sources = local_std;
    else if (package == &app && !strcmp(name, "console"))
        *sources = local_console;
    else if (package == &first && !strcmp(name, "a"))
        *sources = a;
    else if (package == &second && !strcmp(name, "b"))
        *sources = b;
    else if (package == &first && !strcmp(name, "helpers"))
        *sources = helpers_a;
    else if (package == &second && !strcmp(name, "helpers"))
        *sources = helpers_b;
    else
        return 0;
    *count = 1;
    return 1;
}

int main(int argc, char **argv) {
    if (argc != 2 && argc != 3)
        return 2;
    missing_import = argc == 3 && !strcmp(argv[2], "missing");
    FILE *output = fopen(argv[1], "wb");
    if (!output)
        return 2;
    int ok = meo_generate_scoped_project(entry, 1, output, 1, &app, resolve, load, NULL);
    if (fclose(output))
        return 2;
    return ok ? 0 : 1;
}
