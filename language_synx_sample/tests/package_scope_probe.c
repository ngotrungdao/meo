#include "compiler.h"
#include <stdio.h>
#include <string.h>

static int app, first, second;
static int missing_import;
static const Vo4Source entry[] = {
    {"app\\main.vo4", "module app; import a; import b; void main() { print(a.value() + b.value()); }"}
};
static const Vo4Source a[] = {
    {"a\\main.vo4", "module a; import helpers; public int64 value() { return helpers.number(); }"}
};
static const Vo4Source b[] = {
    {"b\\main.vo4", "module b; import helpers; public int64 value() { return helpers.number(); }"}
};
static const Vo4Source helpers_a[] = {
    {"helpers\\first.vo4", "module helpers; struct Point { int64 v_x; } enum Status { Ready } "
     "public int64 number() { Point v_point = Point(40); Status? v_status = Status.Ready; "
     "if (v_status == Status.Ready) { return v_point.v_x; } return 0; }"}
};
static const Vo4Source helpers_b[] = {
    {"helpers\\second.vo4", "module helpers; struct Point { int64 v_x; } enum Status { Ready } "
     "public int64 number() { Point v_point = Point(2); Status? v_status = Status.Ready; "
     "if (v_status == Status.Ready) { return v_point.v_x; } return 0; }"}
};

static const void *resolve(void *context, const void *requester, const char *name) {
    (void)context;
    if (requester == &app && !strcmp(name, "a"))
        return &first;
    if (requester == &app && !strcmp(name, "b"))
        return missing_import ? NULL : &second;
    if ((requester == &first || requester == &second) && !strcmp(name, "helpers"))
        return requester;
    return NULL;
}

static int load(void *context, const void *package, const char *name,
                const Vo4Source **sources, size_t *count) {
    (void)context;
    if (package == &app && !strcmp(name, "app"))
        *sources = entry;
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
    int ok = vo4_generate_scoped_project(entry, 1, output, 1, &app, resolve, load, NULL);
    if (fclose(output))
        return 2;
    return ok ? 0 : 1;
}
