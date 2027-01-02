/* Link only the frontend, core and semantic analysis. The driver calls
   this hook after validating declarations. No output stream is available. */
#include "compiler.h"
#include "sema/sema_internal.h"
#include "../../control/providers/flow_paths_probe.h"

static int checked;

static void check_reference_traits(const MapType *map) {
    enum { indexed = REF_INDEX_READ | REF_INDEX_WRITE };
    /* Check both sides of each encoding boundary without looking up
       synthetic nested IDs in the interning table. */
    if (map_or_set_tag(LIST_NONE) || list_tag(LIST_NONE) || stored_list(LIST_NONE) ||
        !map_or_set_tag(map->id) || list_tag(map->id) || stored_list(map->id) ||
        !list_tag(LIST_EMBED) || nested_list(LIST_EMBED) || stored_list(LIST_EMBED) ||
        !nested_list(LIST_WEAK - 1) || stored_list(LIST_WEAK - 1) ||
        !weak_list(LIST_WEAK) || nested_list(LIST_WEAK) ||
        !nested_list(LIST_VALUE_BASE - 1) || !weak_list(LIST_VALUE_BASE - 1) ||
        weak_list(LIST_VALUE_BASE) || nested_list(LIST_VALUE_BASE) ||
        !value_list(LIST_VALUE_BASE) || !stored_list(value_list_type(NULL_INTEGER)) ||
        list_element_type(value_list_type(NULL_INTEGER)) != NULL_INTEGER)
        fail("incorrect collection storage boundary");
    int set = intern_map_type((MapType){.key = INTEGER, .value = VOID});
    int nested = reference_list_type(EMBEDDED, map->id);
    if (reference_list_type(WEAK, map->id) != nested + LIST_WEAK ||
        reference_list_type(WEAK, LIST_NONE) != LIST_WEAK ||
        reference_list_type(EMBEDDED, LIST_NONE) != LIST_EMBED)
        fail("incorrect list qualifier encoding");
    Module *process = module_builtin((Token){.text = "process"});
    if (runtime_type_named("ChildProcess", process))
        fail("ordinary ChildProcess class still classified as a runtime type");
    Module *native = module_builtin((Token){.text = "native"});
    Module *net = module_builtin((Token){.text = "net"});
    Module user = {.name = "net"};
    if (runtime_type_named("TcpListener", net) || runtime_type_named("TcpStream", net))
        fail("module name alone declared a runtime owner");
    const struct {
        int tag;
        ReferenceKind kind;
        const char *name;
        unsigned capabilities, members;
        RuntimeType runtime;
        Module *module;
    } cases[] = {
        {LIST_NONE, REF_UNTAGGED, NULL, 0, 0},
        {LIST_EMBED, REF_LIST, "List", REF_INDEX_READ | REF_ITERATE, 1},
        {nested, REF_LIST, "List", REF_INDEX_READ | REF_ITERATE, 1},
        {LIST_WEAK, REF_LIST, "List", indexed | REF_ITERATE, 1},
        {nested + LIST_WEAK, REF_LIST, "List", indexed | REF_ITERATE, 1},
        {value_list_type(NULL_INTEGER), REF_LIST, "List", indexed | REF_ITERATE, 1},
        {map->id, REF_MAP, "Map", REF_INDEX_READ | REF_ITERATE, 2},
        {set, REF_SET, "Set", REF_ITERATE, 1},
        {LIST_NONE, REF_RUNTIME, "NativeBuffer", indexed, 0, RT_NATIVE_BUFFER},
        {LIST_NONE, REF_RUNTIME, "NativeView", indexed, 0, RT_NATIVE_VIEW},
        {LIST_NONE, REF_RUNTIME, "NativeResource", REF_RESOURCE_FIELD, 0, RT_NATIVE_RESOURCE},
        {LIST_NONE, REF_RUNTIME, "NativeCallback", 0, 0, RT_NATIVE_CALLBACK},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; ++i) {
        int tag = cases[i].tag;
        ReferenceTraits traits = reference_traits(tag, cases[i].runtime);
        if (cases[i].runtime) {
            Binding binding = {.type = OBJECT, .runtime_type = cases[i].runtime};
            int resource = cases[i].runtime == RT_NATIVE_RESOURCE;
            if (resource_owner(&binding) != resource || resource_accessible(&binding) != resource ||
                resource_borrowed(&binding) || weak_source_compatible(&binding, NULL, LIST_NONE))
                fail("incorrect runtime owner permissions for %s", cases[i].name);
            binding.type = WEAK;
            if (resource_accessible(&binding))
                fail("ordinary weak binding gained resource access");
            for (int mode = RESOURCE_READ; mode <= RESOURCE_MUT; ++mode) {
                binding.resource_mode = mode;
                if (resource_owner(&binding) || resource_borrowed(&binding) != resource ||
                    resource_accessible(&binding) != resource || weak_source_compatible(&binding, NULL, LIST_NONE))
                    fail("incorrect runtime borrow permissions for %s", cases[i].name);
            }
            Module *module = cases[i].module;
            const char *name = cases[i].name;
            if (runtime_type_named(name, module) != cases[i].runtime ||
                runtime_type_named(name, &user) || runtime_type_named(name, module == net ? native : net) ||
                (module && runtime_type_named(name, NULL)))
                fail("incorrect runtime package identity for %s", name);
        }
        CollectionShape shape = collection_shape(tag, NULL);
        if (traits.kind != cases[i].kind || traits.capabilities != cases[i].capabilities ||
            (cases[i].name ? !traits.name || !equal(traits.name, cases[i].name) : traits.name != NULL) ||
            traits.map != (map_or_set_tag(tag) ? map_type(tag) : NULL) || shape.count != cases[i].members)
            fail("incorrect reference classification for tag %d", tag);
    }
    CollectionMember child = collection_shape(nested + LIST_WEAK, NULL).members[0];
    if (child.type != WEAK || child.child != map->id ||
        collection_shape(value_list_type(NULL_INTEGER), NULL).members[0].type != NULL_INTEGER)
        fail("classification changed collection qualifiers");
}

static void check_binding_ids(Function *first, Function *second, Function *refs, Function *task, Class *worker) {
    /* The same generic source produces distinct concrete declarations. */
    reset_bindings();
    bind_parameter(first->parameters);
    BindingId parameter = meo_context->locals->id;
    bind_token(&first->body->token, first->type);
    Binding *original = meo_context->locals;
    if (!parameter || !original->id || parameter == original->id)
        fail("missing or shared declaration identity");
    meo_context->locals = meo_context->locals->next;
    bind_token(&first->body->token, first->type);
    if (meo_context->locals == original || meo_context->locals->id != original->id)
        fail("repeated lowering lost declaration identity");
    reset_bindings();
    bind_parameter(second->parameters);
    if (meo_context->locals->id == parameter)
        fail("specializations shared a parameter");
    bind_token(&second->body->token, second->type);
    if (meo_context->locals->id == original->id)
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
    if (meo_context->locals->id != capture->id)
        fail("capture changed identity during rebinding");

    reset_bindings();
    Token name = {.text = "viewData"};
    bind_token(&name, WEAK);
    meo_context->locals->class_type = require_class((Token){.text = "Mapper"});
    Expression read = {.kind = VARIABLE, .token = name};
    Expression test = {.kind = TYPE_TEST, .token = worker->name, .left = &read};
    Expression negated = {.kind = LOGICAL_NOT, .left = &test};
    Expression either = {.kind = BINARY, .token = {.text = "||"}, .left = &negated, .right = &negated};
    FlowState entry = flow_begin_rhs(&either);
    if (flow_read(meo_context->locals)->class_type != worker || expression_value_type(&negated) != BOOL)
        fail("negated short circuit lost its false proof");
    flow_restore(entry);
    FlowBranch negative = flow_begin_if(&either);
    if (flow_read(meo_context->locals) != meo_context->locals) fail("negative test promoted a weak binding");
    flow_begin_else(&negative);
    if (flow_read(meo_context->locals)->class_type != worker) fail("else lost the common proof");
    flow_end_if(negative, FLOW_NEXT, FLOW_NEXT);
    FlowBranch outer = flow_begin_if(&test);
    Binding *view = object_binding(&read);
    if (view == meo_context->locals || view->id != meo_context->locals->id || view->class_type != worker ||
        meo_context->locals->class_type == worker)
        fail("narrowing changed the declaration");
    FlowBranch inner = flow_begin_if(&test);
    flow_stored(&(Statement){.destination = &read}, 1);
    if (flow_read(meo_context->locals) != meo_context->locals)
        fail("write retained a stale proof");
    flow_begin_else(&inner);
    if (flow_read(meo_context->locals) != view)
        fail("write leaked into sibling branch");
    flow_end_if(inner, FLOW_NEXT, FLOW_NEXT);
    if (flow_read(meo_context->locals) != meo_context->locals)
        fail("conditional write did not invalidate proof");
    flow_begin_else(&outer);
    flow_end_if(outer, FLOW_NEXT, FLOW_NEXT);
    if (flow_read(meo_context->locals) != meo_context->locals)
        fail("branch-local proof escaped");
    reset_bindings();

    Token number = {.text = "numberValue"};
    bind_token(&number, NULL_INTEGER);
    Expression optional = {.kind = VARIABLE, .token = number};
    Expression nil = {.kind = LITERAL, .token = {.text = "null"}};
    Expression guard = {.kind = BINARY, .token = {.text = "!="}, .left = &nil, .right = &optional};
    FlowBranch present = flow_begin_if(&guard);
    if (expression_value_type(&optional) != INTEGER || meo_context->locals->type != NULL_INTEGER)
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

void emit_program(struct MeoSourceBuild *build) {
    (void)build;
    reset_bindings();
    Function *entry = meo_context->functions;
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
    Function *iterate = meo_context->functions;
    while (iterate && !equal(iterate->name.text, "iterate"))
        iterate = iterate->next;
    const Iteration *plan = iterate && iterate->body ? iterate->body->iteration : NULL;
    if (!plan || !plan->map || plan->count != 2 || plan->items[0].type != TEXT ||
        plan->items[1].type != EMBEDDED || !plan->items[1].referent ||
        !equal(plan->items[1].referent->name.text, "Worker"))
        fail("missing or incorrect semantic iteration descriptor");
    check_reference_traits(plan->map);
    Function *buffers = meo_context->functions;
    while (buffers && !equal(buffers->name.text, "buffers"))
        buffers = buffers->next;
    Statement *owner = buffers ? buffers->body : NULL;
    const RuntimeType identities[] = {RT_NATIVE_BUFFER, RT_NATIVE_VIEW};
    for (size_t i = 0; i < sizeof identities / sizeof *identities; ++i) {
        if (!owner || owner->list_type || owner->list_constructor ||
            owner->runtime_type != identities[i] || owner->runtime_constructor != identities[i])
            fail("runtime owner or constructor misclassified");
        Class *referent;
        Type type = declaration_type(owner, &referent);
        bind_declaration(owner, type, referent);
        if (meo_context->locals->class_type || meo_context->locals->list_type || meo_context->locals->runtime_type != identities[i])
            fail("runtime identity lost during binding");
        owner = owner->next;
    }
    reset_bindings();
    Function *nested = meo_context->functions;
    while (nested && !equal(nested->name.text, "nested"))
        nested = nested->next;
    Expression *outer = nested && nested->body ? nested->body->value : NULL;
    Expression *inner = outer ? outer->arguments : NULL;
    if (!outer || !outer->specialization || !inner || !inner->specialization ||
        outer->specialization != inner->specialization || inner->specialization->type != TYPE_INT8)
        fail("nested literal and explicit type arguments must share one specialization");
    Function *refs = meo_context->functions;
    while (refs && !equal(refs->name.text, "refs"))
        refs = refs->next;
    Statement *binding = refs ? refs->body : NULL;
    if (!binding || !binding->value || binding->value->callable_target != inner->specialization ||
        !binding->next || !binding->next->value || !binding->next->value->lambda ||
        !binding->next->value->lambda->captures || binding->next->value->lambda->closure_type)
        fail("references and captures must be resolved before environment generation");
    Function *root = meo_context->functions;
    while (root && !(root->abstract_method && root->generic_origin && equal(root->name.text, "map")))
        root = root->next;
    Class *worker = meo_context->classes;
    while (worker && !equal(worker->name.text, "Worker"))
        worker = worker->next;
    Function *target = root && worker ? generic_implementation(root, worker) : NULL;
    if (!target || !target->body || !target->body->value ||
        !target->body->value->specialization ||
        !equal(target->body->value->specialization->name.text, "relay"))
        fail("incomplete generic interface discovery");
    Function *read = meo_context->functions;
    while (read && !(read->generic_origin && equal(read->name.text, "observeResource")))
        read = read->next;
    Binding *resource = read ? read->parameters : NULL;
    if (!resource || !read->scoped_borrow || !equal(read->scoped_borrow, "resource") ||
        !resource->native_resource_const ||
        !resource->native_resource_release || !equal(resource->native_resource_release->name.text, "drop") ||
        resource->native_resource_release->native_release_thunk)
        fail("resource contract must resolve before lowering");
    Function *task = meo_context->functions;
    while (task && !equal(task->name.text, "taskCapture"))
        task = task->next;
    check_binding_ids(entry->body->value->specialization, inner->specialization, refs, task, worker);
    check_flow_paths();
    checked = 1;
}

int main(void) {
    const char *source =
        "extern \"C\" void drop(c_inout uint8 p);\n"
        "T observeResource<T : value>(const weak NativeResource<drop> rView, T xValue) { return xValue; }\n"
        "void exercise() { observeResource(null, 1); }\n"
        "interface Mapper { T map<T : value>(T inputValue); }\n"
        "class Worker implements Mapper {\n"
        "    T map<T : value>(T inputValue) { return relay(inputValue); }\n"
        "}\n"
        "T relay<T : value>(T inputValue) { return inputValue; }\n"
        "int64 via(weak Mapper mapper) { return mapper?.map(7) ?? 0; }\n"
        "enum Entry { Text, Empty }\n"
        "T keep<T : value>(T xValue) { T savedValue = xValue; return savedValue; }\n"
        "int8 nested() { return keep<int8>(keep(3)); }\n"
        "alias Unary<T : value> = T Function(T);\n"
        "void refs(int8 nValue) { Unary<int8> f = keep; own Unary<int8> owned_g = (int8 xValue) { return nValue; }; }\n"
        "void taskCapture(int64 inputValue) { own Task<void> job = async { keep(inputValue); }; }\n"
        "void iterate(weak Map<string, embed Worker> mapView) { for (string keyValue, weak Worker itemView in mapView) {} }\n"
        "void buffers() { own NativeBuffer bOwner = new NativeBuffer(4); own NativeView v = new NativeView(bOwner, 0, 4); }\n"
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
        "    keep(switch (Entry.Text) { case Entry.Text => \"hi\", default => \"\" });\n"
        "    keep<string>(switch (Entry.Text) { case Entry.Text => \"hi\", default => \"\" });\n"
        "}\n";
    return meo_generate("semantic_expression_probe.meo", source, NULL, 1) && checked ? 0 : 1;
}
