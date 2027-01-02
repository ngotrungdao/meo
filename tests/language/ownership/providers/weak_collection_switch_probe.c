#include "compiler.h"

static int validate(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    (void)context; (void)generated; (void)declarations; (void)symbols;
    return 1;
}

int main(void) {
    const MeoSource source = {
        "switches.meo",
        "class Item {} void main() { own Set<weak Item> items = new Set<weak Item>(); }"
    };
    FILE *output = fopen("switch-probe-output.c", "w+b");
    FILE *declarations = fopen("switch-probe-declarations.txt", "w+b");
    FILE *symbols = fopen("switch-probe-symbols.txt", "w+b");
    if (!output || !declarations || !symbols)
        return 2;
    int disabled = meo_generate_native_project_with_options(
        &source, 1, output, 1, NULL, NULL, declarations, symbols, validate, NULL, MEO_DISABLE_WEAK_SETS);
    int enabled = meo_generate_native_project(
        &source, 1, output, 1, NULL, NULL, declarations, symbols, validate, NULL);
    int enabled_default = meo_generate(source.path, source.text, output, 1);
    int disabled_again = meo_generate_native_project_with_options(
        &source, 1, output, 1, NULL, NULL, declarations, symbols, validate, NULL, MEO_DISABLE_WEAK_SETS);
    fclose(output);
    fclose(declarations);
    fclose(symbols);
    return disabled || !enabled || !enabled_default || disabled_again;
}
