#include "compiler.h"

static int validate(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    (void)context; (void)generated; (void)declarations; (void)symbols;
    return 1;
}

int main(void) {
    const Vo4Source source = {
        "switches.vo4",
        "class Item {} void main() { Set<weak Item> s_items = new Set<weak Item>(); }"
    };
    FILE *output = fopen("switch-probe-output.c", "w+b");
    FILE *declarations = fopen("switch-probe-declarations.txt", "w+b");
    FILE *symbols = fopen("switch-probe-symbols.txt", "w+b");
    if (!output || !declarations || !symbols)
        return 2;
    int disabled = vo4_generate_native_project_with_options(
        &source, 1, output, 1, NULL, NULL, declarations, symbols, validate, NULL, VO4_DISABLE_WEAK_SETS);
    int enabled = vo4_generate_native_project(
        &source, 1, output, 1, NULL, NULL, declarations, symbols, validate, NULL);
    int enabled_default = vo4_generate(source.path, source.text, output, 1);
    int disabled_again = vo4_generate_native_project_with_options(
        &source, 1, output, 1, NULL, NULL, declarations, symbols, validate, NULL, VO4_DISABLE_WEAK_SETS);
    fclose(output);
    fclose(declarations);
    fclose(symbols);
    return disabled || !enabled || !enabled_default || disabled_again;
}
