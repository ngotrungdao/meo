#include "../sema/sema_internal.h"
#include <stdarg.h>
#include <string.h>

static const char *initialization_format(const char *pattern, ...) {
    va_list arguments;
    char local[256];
    int length;
    char *buffer;
    va_start(arguments, pattern);
    length = vsnprintf(local, sizeof(local), pattern, arguments);
    va_end(arguments);
    if (length < 0) fail("could not format static initialization diagnostic");
    buffer = allocate((size_t)length + 1);
    if ((size_t)length < sizeof(local)) {
        memcpy(buffer, local, (size_t)length + 1);
        return buffer;
    }
    va_start(arguments, pattern);
    vsnprintf(buffer, (size_t)length + 1, pattern, arguments);
    va_end(arguments);
    return buffer;
}

/* Lowering has already resolved names, specializations and exact dispatch.
   Collect only dependencies that normal execution cannot skip. In particular,
   the suspension pass's union of possible targets is too broad here. */
typedef struct InitNode InitNode;
typedef struct InitEdge {
    InitNode *target;
    Token site;
    struct InitEdge *next;
} InitEdge;

struct InitNode {
    Binding *field;
    Function *function;
    InitEdge *pending;
    InitNode *parent;
    const char *label;
    int active, done;
};

static InitNode *node(Binding *field, Function *fn) {
    InitNode **slot = field ? &field->init_node : &fn->init_node;
    if (!*slot) {
        *slot = allocate(sizeof(InitNode));
        (*slot)->field = field;
        (*slot)->function = fn;
    }
    return *slot;
}

static void dependency(InitNode *from, InitNode *to, Token site) {
    InitEdge *edge = allocate(sizeof(*edge));
    *edge = (InitEdge){to, site, from->pending};
    from->pending = edge;
}

static void expression(InitNode *from, Expression *e) {
    if (!e || e->kind == LAMBDA) return;
    if (e->static_access)
        dependency(from, node(e->static_access, NULL), e->token);
    expression(from, e->left);
    if (e->weak_access || (e->kind == BINARY &&
        (equal(e->token.text, "&&") || equal(e->token.text, "||") || equal(e->token.text, "??"))))
        return;
    expression(from, e->right);
    for (Expression *arg = e->arguments; arg; arg = arg->next)
        expression(from, arg);
    if (e->direct_call)
        dependency(from, node(NULL, e->direct_call), e->token);
}

/* Return whether all paths continue to the next statement. A catch can
   recover from a cycle, so leave protected paths to the runtime. */
static int statements(InitNode *from, Statement *s) {
    for (; s; s = s->next) {
        expression(from, s->destination);
        if (!s->assign_if_absent) expression(from, s->value);
        switch (s->kind) {
        case IF: {
            InitNode yes = {0}, no = {0};
            int through_yes = statements(&yes, s->body);
            int through_no = statements(&no, s->alternative);
            for (InitEdge *a = yes.pending; a; a = a->next)
                for (InitEdge *b = no.pending; b; b = b->next)
                    if (a->target == b->target) {
                        dependency(from, a->target, a->site);
                        break;
                    }
            if (!through_yes || !through_no) return 0;
            break;
        }
        case TRY:
            if (s->catches || !statements(from, s->body) || !statements(from, s->finally_body))
                return 0;
            break;
        case BLOCK:
            if (!statements(from, s->body)) return 0;
            break;
        case DECLARE: case INVOKE: case OWN: case OBSERVE: case ASSIGN: case SUPER:
            break;
        default:
            return 0;
        }
    }
    return 1;
}

static void enter(InitNode *n, InitNode *parent) {
    n->active = 1;
    n->parent = parent;
    if (n->field) {
        expression(n, n->field->initializer);
    } else {
        Function *fn = n->function;
        Class *owner = fn->owner;
        if (class_initializer(fn) && owner->base && owner->base->constructor)
            dependency(n, node(NULL, class_constructor(owner->base, fn->body && fn->body->kind == SUPER ? fn->body->value->arguments : NULL)), fn->name);
        statements(n, fn->body);
    }
}

static const char *label(InitNode *n) {
    if (n->field)
        return initialization_format("%s.%s", n->field->declaring_class->name.text, n->field->name);
    Function *fn = n->function;
    if (fn->owner) return initialization_format("%s.%s()", fn->owner->name.text, fn->name.text);
    return initialization_format("%s()", fn->name.text);
}

static void check_back_edge(InitNode *last, InitEdge *edge) {
    InitNode *first = edge->target;
    int has_field = 0;
    for (InitNode *n = last; ; n = n->parent) {
        if (n->field) has_field = 1;
        if (n == first) break;
    }
    if (!has_field) return; /* Ordinary function recursion. */
    /* Fill backwards to avoid allocating every suffix of a long chain. */
    size_t length = 0;
    for (InitNode *n = last; ; n = n->parent) {
        n->label = label(n);
        length += strlen(n->label) + 4;
        if (n == first) break;
    }
    size_t offset = length;
    char *chain = allocate(length + strlen(first->label) + 1);
    memcpy(chain + offset, first->label, strlen(first->label) + 1);
    for (InitNode *n = last; ; n = n->parent) {
        const char *name = n->label;
        offset -= 4;
        memcpy(chain + offset, " -> ", 4);
        offset -= strlen(name);
        memcpy(chain + offset, name, strlen(name));
        if (n == first) break;
    }
    locate(edge->site);
    fail("circular static initialization: %s", chain);
}

/* Use an explicit DFS stack so long chains of independent declarations
   do not consume the compiler's native call stack. */
void sema_check_static_cycles(void) {
    for (Class *c = meo_context->classes; c; c = c->next) {
        for (Binding *field = c->static_fields; field; field = field->next) {
            InitNode *n = node(field, NULL);
            if (n->done) continue;
            enter(n, NULL);
            while (n) {
                InitEdge *edge = n->pending;
                if (!edge) {
                    n->active = 0;
                    n->done = 1;
                    n = n->parent;
                    continue;
                }
                n->pending = edge->next;
                if (edge->target->active) check_back_edge(n, edge);
                else if (!edge->target->done) {
                    enter(edge->target, n);
                    n = edge->target;
                }
            }
        }
    }
}
