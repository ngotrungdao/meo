/* Link only the frontend, core and semantic analysis. The driver calls
   this hook after validating declarations. No output stream is available. */
#include "compiler.h"
#include "compiler_internal.h"
#include "flow_paths_probe.h"

static int checked;

static void check_binding_ids(Function *first, Function *second, Function *refs, Function *task, Class *worker) {
    /* The same generic source produces distinct concrete declarations. */
    reset_bindings();
    bind_parameter(first->parameters);
    BindingId parameter = locals->id;
    bind_token(&first->body->token, first->type);
    Binding *original = locals;
    if (!parameter || !original->id || parameter == original->id)
        fail("missing or shared declaration identity");
    locals = locals->next;
    bind_token(&first->body->token, first->type);
    if (locals == original || locals->id != original->id)
        fail("repeated lowering lost declaration identity");
    reset_bindings();
    bind_parameter(second->parameters);
    if (locals->id == parameter)
        fail("specializations shared a parameter");
    bind_token(&second->body->token, second->type);
    if (locals->id == original->id)
        fail("specializations shared a local");

    Binding *capture = refs->body->next->value->lambda->captures;
    if (!task || !task->body || !task->body->value || !task->body->value->lambda)
        fail("missing task literal");
    Binding *async_capture = task->body->value->lambda->captures;
    if (!capture->id || capture->id == refs->parameters->id || !async_capture ||
        !async_capture->id || async_capture->id == task->parameters->id)
        fail("capture reused its source identity");
    reset_bindings();
    bind_parameter(capture);
    if (locals->id != capture->id)
        fail("capture changed identity during rebinding");

    reset_bindings();
    Token name = {.text = "w_view"};
    bind_token(&name, WEAK);
    locals->class_type = require_class((Token){.text = "Mapper"});
    Expression read = {.kind = VARIABLE, .token = name};
    Expression test = {.kind = TYPE_TEST, .token = worker->name, .left = &read};
    Expression negated = {.kind = LOGICAL_NOT, .left = &test};
    Expression either = {.kind = BINARY, .token = {.text = "||"}, .left = &negated, .right = &negated};
    FlowState entry = flow_begin_rhs(&either);
    if (flow_read(locals)->class_type != worker || expression_value_type(&negated) != BOOL)
        fail("negated short circuit lost its false proof");
    flow_restore(entry);
    FlowBranch negative = flow_begin_if(&either);
    if (flow_read(locals) != locals) fail("negative test promoted a weak binding");
    flow_begin_else(&negative);
    if (flow_read(locals)->class_type != worker) fail("else lost the common proof");
    flow_end_if(negative, FLOW_NEXT, FLOW_NEXT);
    FlowBranch outer = flow_begin_if(&test);
    Binding *view = object_binding(&read);
    if (view == locals || view->id != locals->id || view->class_type != worker ||
        locals->class_type == worker)
        fail("narrowing changed the declaration");
    FlowBranch inner = flow_begin_if(&test);
    flow_stored(&(Statement){.destination = &read}, 1);
    if (flow_read(locals) != locals)
        fail("write retained a stale proof");
    flow_begin_else(&inner);
    if (flow_read(locals) != view)
        fail("write leaked into sibling branch");
    flow_end_if(inner, FLOW_NEXT, FLOW_NEXT);
    if (flow_read(locals) != locals)
        fail("conditional write did not invalidate proof");
    flow_begin_else(&outer);
    flow_end_if(outer, FLOW_NEXT, FLOW_NEXT);
    if (flow_read(locals) != locals)
        fail("branch-local proof escaped");
    reset_bindings();

    Token number = {.text = "v_number"};
    bind_token(&number, NULL_INTEGER);
    Expression optional = {.kind = VARIABLE, .token = number};
    Expression nil = {.kind = LITERAL, .token = {.text = "null"}};
    Expression guard = {.kind = BINARY, .token = {.text = "!="}, .left = &nil, .right = &optional};
    FlowBranch present = flow_begin_if(&guard);
    if (expression_value_type(&optional) != INTEGER || locals->type != NULL_INTEGER)
        fail("nullable read changed storage or missed its proof");
    flow_begin_else(&present);
    if (expression_value_type(&optional) != NULL_INTEGER)
        fail("presence leaked to the absent arm");
    FlowRoutes result = flow_end_if(present, FLOW_NEXT, FLOW_ROUTE(FLOW_THROW));
    if (!(result & FLOW_NEXT) || !(result & FLOW_ROUTE(FLOW_THROW)) ||
        expression_value_type(&optional) != INTEGER)
        fail("throw path invalidated a continuing proof");
    FlowBranch rewrite = flow_begin_if(&guard);
    flow_stored(&(Statement){.destination = &optional}, 1);
    flow_begin_else(&rewrite);
    result = flow_end_if(rewrite, FLOW_ROUTE(FLOW_RETURN), FLOW_NEXT);
    if (result != FLOW_ROUTE(FLOW_RETURN))
        fail("an impossible null path reopened the block");
    reset_bindings();
}

void emit_program(FILE *destination, FILE *declarations, FILE *symbols, FILE *header) {
    (void)destination;
    (void)declarations;
    (void)symbols;
    (void)header;
    reset_bindings();
    Function *entry = functions;
    while (entry && !equal(entry->name.text, "main"))
        entry = entry->next;
    if (!entry)
        fail("missing entry point");
    Statement *statement = entry->body;
    const Type expected[] = {NULL_INTEGER, INTEGER, BOOL, FLOAT, TEXT, NULL_INT8, TEXT};
    for (size_t i = 0; i < sizeof expected / sizeof *expected; ++i) {
        if (!statement || !statement->value || !statement->value->specialization ||
            expression_value_type(statement->value) != expected[i])
            fail("unexpected semantic type at expression %u", (unsigned)i);
        Statement *explicit_call = statement->next;
        if (!explicit_call || !explicit_call->value ||
            explicit_call->value->specialization != statement->value->specialization)
            fail("inferred and explicit calls differ at expression %u", (unsigned)i);
        statement = explicit_call->next;
    }
    if (statement)
        fail("unexpected extra expression");
    /* This body has no generic operations. Resolution must still precede C emission. */
    Function *iterate = functions;
    while (iterate && !equal(iterate->name.text, "iterate"))
        iterate = iterate->next;
    const Iteration *plan = iterate && iterate->body ? iterate->body->iteration : NULL;
    if (!plan || !plan->map || plan->count != 2 || plan->items[0].type != TEXT ||
        plan->items[1].type != EMBEDDED || !plan->items[1].referent ||
        !equal(plan->items[1].referent->name.text, "Worker"))
        fail("missing or incorrect semantic iteration descriptor");
    Function *nested = functions;
    while (nested && !equal(nested->name.text, "nested"))
        nested = nested->next;
    Expression *outer = nested && nested->body ? nested->body->value : NULL;
    Expression *inner = outer ? outer->arguments : NULL;
    if (!outer || !outer->specialization || !inner || !inner->specialization ||
        outer->specialization != inner->specialization || inner->specialization->type != TYPE_INT8)
        fail("nested literal and explicit type arguments must share one specialization");
    Function *refs = functions;
    while (refs && !equal(refs->name.text, "refs"))
        refs = refs->next;
    Statement *binding = refs ? refs->body : NULL;
    if (!binding || !binding->value || binding->value->callable_target != inner->specialization ||
        !binding->next || !binding->next->value || !binding->next->value->lambda ||
        !binding->next->value->lambda->captures || binding->next->value->lambda->closure_type)
        fail("references and captures must be resolved before environment generation");
    Function *root = functions;
    while (root && !(root->abstract_method && root->generic_origin && equal(root->name.text, "map")))
        root = root->next;
    Class *worker = classes;
    while (worker && !equal(worker->name.text, "Worker"))
        worker = worker->next;
    Function *target = root && worker ? interface_implementation(root, worker) : NULL;
    if (!target || !target->body || !target->body->value ||
        !target->body->value->specialization ||
        !equal(target->body->value->specialization->name.text, "relay"))
        fail("incomplete generic interface discovery");
    Function *read = functions;
    while (read && !(read->generic_origin && equal(read->name.text, "observeResource")))
        read = read->next;
    Binding *resource = read ? read->parameters : NULL;
    if (!resource || !read->borrows_resource || !resource->native_resource_const ||
        !resource->native_resource_release || !equal(resource->native_resource_release->name.text, "drop") ||
        resource->native_resource_release->native_release_thunk)
        fail("resource contract must resolve before lowering");
    Function *task = functions;
    while (task && !equal(task->name.text, "taskCapture"))
        task = task->next;
    check_binding_ids(entry->body->value->specialization, inner->specialization, refs, task, worker);
    check_flow_paths();
    checked = 1;
}

int main(void) {
    const char *source =
        "extern \"C\" void drop(c_inout uint8 v_p);\n"
        "T observeResource<T : value>(const NativeResource<drop> w_r, T v_x) { return v_x; }\n"
        "void exercise() { observeResource(null, 1); }\n"
        "interface Mapper { T map<T : value>(T v_input); }\n"
        "class Worker implements Mapper {\n"
        "    T map<T : value>(T v_input) { return relay(v_input); }\n"
        "}\n"
        "T relay<T : value>(T v_input) { return v_input; }\n"
        "int64 via(Mapper w_mapper) { return w_mapper?.map(7) ?? 0; }\n"
        "struct Entry { string v_text; }\n"
        "T keep<T : value>(T v_x) { T v_saved = v_x; return v_saved; }\n"
        "int8 nested() { return keep<int8>(keep(3)); }\n"
        "alias Unary<T : value> = T Function(T);\n"
        "void refs(int8 v_n) { Unary<int8> v_f = keep; Unary<int8> s_g = (int8 v_x) { return v_n; }; }\n"
        "void taskCapture(int64 v_input) { Task<void> s_job = async { keep(v_input); }; }\n"
        "void iterate(Map<string, embed Worker> w_map) { for (string v_key, Worker w_item in w_map) {} }\n"
        "int64? absent() { return null; }\n"
        "void main() {\n"
        "    keep(absent());\n"
        "    keep<int64?>(absent());\n"
        "    keep(absent() ?? 7);\n"
        "    keep<int64>(absent() ?? 7);\n"
        "    keep(true);\n"
        "    keep<bool>(true);\n"
        "    keep(1 + 0.5);\n"
        "    keep<float64>(1 + 0.5);\n"
        "    keep(switch (true) { case true => \"yes\", case false => \"no\" });\n"
        "    keep<string>(switch (true) { case true => \"yes\", case false => \"no\" });\n"
        "    keep(\"42\".tryParseInt8());\n"
        "    keep<int8?>(\"42\".tryParseInt8());\n"
        "    keep(switch (Entry(\"hi\")) { case Entry(v_name) => v_name, default => \"\" });\n"
        "    keep<string>(switch (Entry(\"hi\")) { case Entry(v_name) => v_name, default => \"\" });\n"
        "}\n";
    return vo4_generate("semantic_expression_probe.vo4", source, NULL, 1) && checked ? 0 : 1;
}
