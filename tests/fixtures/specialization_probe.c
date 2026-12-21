/* Exercise all three budgets together, without generating thousands of
   C bodies. A failed build must leave a fresh cache for the next build. */
#include "compiler.h"
#include "compiler_internal.h"

static int completed;

void emit_program(FILE *destination, FILE *declarations, FILE *symbols, FILE *header) {
    (void)destination;
    (void)declarations;
    (void)symbols;
    (void)header;
    unsigned values = 0, objects = 0, calls = 0;
    for (StructType *s = structs; s; s = s->next)
        values += s->generic_instance != NULL;
    for (Class *c = classes; c; c = c->next)
        objects += c->generic_instance != NULL;
    for (Function *f = functions; f; f = f->next)
        if (f->generic_instance) {
            if (f->generic_instance->result.function != f || f->generic_instance->id != ++calls)
                fail("inconsistent specialization identity");
        }
    if (values != 1024 || objects != 1024 || calls != 1024)
        fail("unexpected specialization counts %u, %u, %u", values, objects, calls);
    completed++;
}

static int generate(int overflow) {
    static char source[65536];
    size_t used = 0;
    for (unsigned i = 0; i < 33; ++i)
        used += snprintf(source + used, sizeof source - used, "struct S%u { int64 v_x; }\n", i);
    used += snprintf(source + used, sizeof source - used,
        "struct Pair<A : value, B : value> { A v_x; B v_y; }\n"
        "class Owner<A : value, B : value> {}\n"
        "void use<A : value, B : value>() { Pair<A,B> v_pair; Owner<A,B> w_owner; }\n"
        "void main() {\n");
    for (unsigned i = 0; i < 1024; ++i)
        used += snprintf(source + used, sizeof source - used,
                         "use<S%u,S%u>();\n", i / 32, i % 32);
    /* Repeated hits at capacity must not consume another ID. */
    snprintf(source + used, sizeof source - used,
             "use<S0,S0>(); use<S31,S31>(); %s }\n", overflow ? "use<S32,S0>();" : "");
    return vo4_generate("specialization_probe.vo4", source, NULL, 1);
}

int main(void) {
    return generate(0) && !generate(1) && generate(0) && completed == 2 ? 0 : 1;
}
