#include "parser_internal.h"

static void parse_try(Parser *p, Statement *node, int depth);

static int starts_owner(Parser *p) {
    Parser lookahead = *p;
    if (p->token.kind != NAME)
        return 0;
    if (equal(p->token.text, "List") || equal(p->token.text, "Map") || equal(p->token.text, "Set"))
        return 1;
    advance(&lookahead);
    if (take(&lookahead, ".")) {
        if (lookahead.token.kind != NAME) {
            locate(p->token);
            return 0;
        }
        advance(&lookahead);
    }
    int valid = !take(&lookahead, "<") || parser_skip_type_list(&lookahead);
    take(&lookahead, "?");
    locate(p->token);
    return valid && lookahead.token.kind == NAME;
}

int parser_has_prefix(const char *name, char prefix) {
    if (*name == '_')
        name++;
    return name[0] == prefix && name[1] == '_' && name[2];
}

void parser_binding(Parser *p, Binding *binding, int allow_embedded) {
    TypeArgument *argument = parser_current_type_argument(p);
    if (argument && argument->type == OBJECT) {
        Token type_name = p->token;
        advance(p);
        Token name = parser_name(p, 0);
        int field = allow_embedded && p->generic_class_body;
        int embedded = field && parser_has_prefix(name.text, 'e');
        if (!embedded && !parser_has_prefix(name.text, 'w')) {
            locate(name);
            fail(field ? "object type parameter '%s' requires a w_ or e_ field" :
                        "object type parameter '%s' requires a w_ or _w_ parameter",
                 type_name.text);
        }
        binding->type = embedded ? EMBEDDED : WEAK;
        binding->name = name.text;
        binding->declaration = name;
        binding->class_type = argument->class_type;
        binding->list_type = argument->list_type;
    } else if (parser_current_type(p)) {
        binding->type = parser_type(p);
        StructType *structure = struct_for_type(binding->type);
        if (structure && structure->callable_type) {
            binding->name = parser_binding_name(p, binding, 0);
            if (allow_embedded && parser_has_prefix(binding->name, 'e')) {
                binding->type = EMBEDDED;
                binding->callable_signature = structure;
            } else if (!parser_has_prefix(binding->name, 'v')) {
                fail("callable binding '%s' requires a v_ parameter/value or e_ embedded field",
                     binding->name);
            }
        } else {
            binding->name = parser_binding_name(p, binding, 1);
        }
    } else {
        binding->type = WEAK;
        if (equal(p->token.text, "Channel"))
            fail("Channel<T> requires a strong local owner; pass an endpoint instead");
        int isolate = equal(p->token.text, "Isolate");
        int task = isolate || equal(p->token.text, "Task");
        binding->class_name = parser_object_type(p, &binding->list_type, &binding->runtime_type);
        if (binding->runtime_type == RT_NATIVE_RESOURCE && allow_embedded && take(p, "<")) {
            binding->native_resource_contract = parser_named_type(p);
            require(p, ">");
        }
        int optional = take(p, "?");
        check_runtime_storage(binding->runtime_type, binding->native_resource_contract.text != NULL);
        binding->name = parser_binding_name(p, binding, 0);
        if (task && !parser_has_prefix(binding->name, 'w') &&
            !(allow_embedded && parser_has_prefix(binding->name, 'e')))
            fail("%s<T> requires a weak parameter or a weak or embedded field",
                 isolate ? "Isolate" : "Task");
        if (binding->native_resource_contract.text) {
            if (optional || !parser_has_prefix(binding->name, 'e'))
                fail("NativeResource field requires an e_ name and exact release contract");
            binding->type = EMBEDDED;
            return;
        }
        if (!binding->list_type && parser_has_prefix(binding->name, 'v')) {
            binding->type = p->generic_signature_probe && binding->class_name.generic_type ?
                            INTEGER : intern_struct(binding->class_name)->type;
            StructType *structure = struct_for_type(binding->type);
            if (structure) {
                structure->value_use = binding->class_name;
                if (structure->native_opaque)
                    fail("opaque C struct '%s' cannot be used as a value", structure->name.text);
            }
            if (optional)
                binding->type = p->generic_signature_probe && binding->class_name.generic_type ?
                                nullable_type(INTEGER) : parser_nullable_named_struct(binding->class_name);
        }
        else if (optional)
            fail("only value types can be marked nullable");
        else if (allow_embedded && parser_has_prefix(binding->name, 'e'))
            binding->type = EMBEDDED;
        else if (!parser_has_prefix(binding->name, 'w'))
            fail("object %s '%s' requires %s", allow_embedded ? "field" : "parameter",
                 binding->name, allow_embedded ? "w_ or e_" : "w_");
    }
}

/* Leave calls, names, labels and a user type named final alone. */
Token *parser_final(Parser *p) {
    if (!equal(p->token.text, "final")) return NULL;
    Parser next = *p;
    advance(&next);
    if (!parser_current_type(&next) && !starts_owner(&next) && !equal(next.token.text, "ReceiveResult") &&
        !parser_current_type_argument(&next)) {
        locate(p->token);
        return NULL;
    }
    Token *site = allocate(sizeof(*site));
    *site = p->token;
    advance(p);
    return site;
}

static void callable_initializer(Parser *p, Statement *node) {
    if (parser_has_prefix(node->token.text, 's')) node->kind = OWN;
    else if (parser_has_prefix(node->token.text, 'v') || parser_has_prefix(node->token.text, 'w'))
        node->kind = DECLARE;
    else fail("callable local '%s' requires s_, v_, or w_ ownership", node->token.text);
    if (take(p, "=")) node->value = parse_expression(p, 1, 0);
    if (node->kind == OWN && !node->value)
        fail("strong callable local '%s' requires a closure initializer", node->token.text);
}

static void parse_object_local(Parser *p, Statement *node) {
    const char *name;
    int channel = equal(p->token.text, "Channel");
    int endpoint = equal(p->token.text, "Sender") || equal(p->token.text, "Receiver");
    int isolate = equal(p->token.text, "Isolate");
    int task = isolate || equal(p->token.text, "Task");
    node->kind = OWN;
    node->class_name = parser_object_type(p, &node->list_type, &node->runtime_type);
    int optional = take(p, "?");
    node->token = parser_name(p, 0);
    name = node->token.text;
    StructType *callable = !node->runtime_type && !node->list_type ? find_struct(node->class_name) : NULL;
    if (callable && callable->callable_type) {
        require_visible(node->class_name, callable->exported);
        node->type = optional ? parser_nullable_named_struct(node->class_name) : callable->type;
        callable_initializer(p, node);
        return;
    }
    if (channel && !parser_has_prefix(name, 's'))
        fail("Channel<T> requires a strong local owner");
    if (endpoint && !parser_has_prefix(name, 'v'))
        fail("channel endpoints require a v_ local");
    if (task && !parser_has_prefix(name, 's') && !parser_has_prefix(name, 'w'))
        fail("%s<T> requires an s_ or w_ local", isolate ? "Isolate" : "Task");
    if (!parser_has_prefix(name, 's') &&
        !(node->runtime_type == RT_NATIVE_BUFFER && parser_has_prefix(name, 'w')))
        check_runtime_storage(node->runtime_type, 0);
    if (!node->list_type && parser_has_prefix(name, 'v')) {
        node->kind = DECLARE;
        node->type = intern_struct(node->class_name)->type;
        StructType *structure = struct_for_type(node->type);
        structure->value_use = node->class_name;
        if (structure->native_opaque)
            fail("opaque C struct '%s' cannot be used as a value", structure->name.text);
        if (optional)
            node->type = parser_nullable_named_struct(node->class_name);
        if (take(p, "="))
            node->value = parse_expression(p, 1, 0);
        return;
    }
    if (optional)
        fail("only value types can be marked nullable");
    if (parser_has_prefix(name, 'w')) {
        node->kind = OBSERVE;
        if (take(p, "="))
            node->value = parse_expression(p, 1, 0);
        return;
    }
    if (!parser_has_prefix(name, 's'))
        fail("object local '%s' requires s_ or w_", name);
    require(p, "=");
    if (ready_owner(node->runtime_type)) {
        node->value = parse_expression(p, 1, 0);
        return;
    }
    if (task) {
        if (!equal(p->token.text, isolate ? "isolate" : "async"))
            fail(isolate ? "strong Isolate<T> requires an isolate initializer" :
                 "strong Task<T> requires an async initializer");
        node->value = parse_expression(p, 1, 0);
        return;
    }
    if (node->class_name.generic_type && parser_starts_lambda(p)) {
        node->type = intern_struct(node->class_name)->type;
        node->value = parse_expression(p, 1, 0);
        return;
    }
    SourceRange initializer = p->token.range;
    require(p, "new");
    if (equal(p->token.text, "Isolate"))
        fail("Isolate<T> requires an isolate initializer");
    if (equal(p->token.text, "Task"))
        fail("Task<T> requires an async initializer");
    /* An imported module named like a class still wins in new M.copy(...).
       Allow new M.Type.copy(...) through the normal qualified name path. */
    Parser probe = *p;
    advance(&probe);
    int local_copy = !node->list_type && !node->runtime_type && p->token.kind == NAME &&
                     take(&probe, ".") && equal(probe.token.text, "copy") &&
                     !imported_module(p->unit, p->token.text);
    locate(p->token);
    if (local_copy) {
        node->constructor = parser_symbol(p);
        node->constructor.qualified = selective_module(p->unit, node->constructor.text);
    } else {
        node->constructor = parser_object_type(p, &node->list_constructor, &node->runtime_constructor);
    }
    if (!node->list_type && !node->runtime_type && !node->list_constructor &&
        !node->runtime_constructor && take(p, ".")) {
        require(p, "copy");
        node->copy_constructor = 1;
    }
    if (!node->list_type && !node->list_constructor && !node->runtime_type && !node->runtime_constructor)
        node->constructor = contextual_constructor(node->constructor, node->class_name);
    require(p, "(");
    node->value = allocate(sizeof(*node->value));
    node->value->unsafe_context = p->unsafe_depth != 0;
    parser_arguments(p, node->value, 0);
    node->value->range = consumed(p, initializer);
    if (node->copy_constructor && take(p, "??")) {
        SourceRange fallback = p->token.range;
        require(p, "new");
        Expression *value = allocate(sizeof(*value));
        value->kind = NEW_OBJECT;
        value->unsafe_context = p->unsafe_depth != 0;
        value->token = parser_object_type(p, &value->list_type, &value->runtime_type);
        require(p, "(");
        parser_arguments(p, value, 0);
        value->range = consumed(p, fallback);
        node->copy_fallback = value;
    }
}

static int starts_base_constructor(Parser *p) {
    if (!equal(p->token.text, "super")) return 0;
    Parser probe = *p;
    advance(&probe);
    return equal(probe.token.text, "(");
}

static void parse_control(Parser *p, Statement *node, int depth) {
    if (depth > 256)
        fail("control-flow nesting limit exceeded");
    node->kind = take(p, "if") ? IF : WHILE;
    if (node->kind == WHILE)
        require(p, "while");
    require(p, "(");
    node->value = parse_expression(p, 1, 0);
    require(p, ")");
    node->body = parser_block(p, depth + 1);
    if (node->kind == IF && take(p, "else")) {
        if (equal(p->token.text, "if")) {
            node->alternative = allocate(sizeof(*node->alternative));
            node->alternative->token = p->token;
            parse_control(p, node->alternative, depth + 1);
            node->alternative->range = consumed(p, node->alternative->token.range);
        } else {
            node->alternative = parser_block(p, depth + 1);
        }
    }
}

static void parse_iteration_binding(Parser *p, Token *name, Type *type, Token *class_name, int *collection) {
    if (parser_starts_collection(p)) {
        *class_name = parser_object_type(p, collection, &(RuntimeType){0});
        *name = parser_name(p, 0);
        if (!parser_has_prefix(name->text, 'w'))
            fail("collection iteration requires a w_ binding");
        return;
    }
    TypeArgument *argument = parser_current_type_argument(p);
    Type item_type = parser_current_type(p);
    Token type_name = p->token;
    if (item_type)
        advance(p);
    else
        type_name = parser_collection_referent(p);
    int optional = take(p, "?");
    *name = parser_name(p, 0);
    if (argument && argument->type == OBJECT && !parser_has_prefix(name->text, 'w'))
        fail("object iteration requires a w_ binding");
    if (parser_has_prefix(name->text, 'v')) {
        *type = item_type ? item_type : intern_struct(type_name)->type;
        if (optional && !(*type = nullable_type(*type)))
            fail("only value types can be marked nullable");
    } else {
        if (item_type || optional || !parser_has_prefix(name->text, 'w'))
            fail("for-in element requires a matching v_ or w_ binding");
        *class_name = type_name;
    }
}

static void parse_switch_statement(Parser *p, Statement *node, int depth) {
    if (depth > 256)
        fail("switch nesting limit exceeded");
    node->kind = SWITCH;
    require(p, "(");
    node->value = parse_expression(p, 1, 0);
    require(p, ")");
    node->switch_arms = parser_switch_arms(p, 0, depth);
}

Statement *parser_statement(Parser *p, int depth) {
    Statement *node = allocate(sizeof(*node));
    SourceRange range = p->token.range;
    node->final_site = parser_final(p);
    if (p->token.kind == NAME) {
        Parser probe = *p;
        advance(&probe);
        locate(p->token);
        if (equal(probe.token.text, ":")) {
            node->loop_label = allocate(sizeof(Token));
            *node->loop_label = parser_name(p, 0);
            require(p, ":");
            if (!equal(p->token.text, "while") && !equal(p->token.text, "for")) {
                locate(*node->loop_label);
                fail("a label must name a while or for-in loop");
            }
        }
    }
    node->token = p->token;
    if (take(p, "atomic")) {
        node->kind = BLOCK;
        node->atomic_block = 1;
        node->body = parser_block(p, depth + 1);
    } else if (take(p, "unsafe")) {
        node->kind = BLOCK;
        node->unsafe_block = 1;
        p->unsafe_depth++;
        node->body = parser_block(p, depth + 1);
        p->unsafe_depth--;
    } else if (equal(p->token.text, "{")) {
        node->kind = BLOCK;
        node->body = parser_block(p, depth + 1);
    } else if (take(p, "try")) {
        parse_try(p, node, depth);
    } else if (take(p, "switch")) {
        parse_switch_statement(p, node, depth);
    } else if (take(p, "throw")) {
        node->kind = THROW;
        node->value = parse_expression(p, 1, 0);
    } else if (take(p, "rethrow")) {
        node->kind = RETHROW;
    } else if (equal(p->token.text, "if") || equal(p->token.text, "while")) {
        parse_control(p, node, depth);
    } else if (take(p, "for")) {
        node->kind = FOR_IN;
        require(p, "(");
        parse_iteration_binding(p, &node->token, &node->type, &node->class_name, &node->list_type);
        if (take(p, ","))
            parse_iteration_binding(p, &node->iteration_value, &node->iteration_type,
                                    &node->iteration_class, &node->iteration_collection);
        require(p, "in");
        node->value = parse_expression(p, 1, 0);
        require(p, ")");
        node->body = parser_block(p, depth + 1);
    } else if (starts_base_constructor(p) && take(p, "super")) {
        node->kind = SUPER;
        node->value = allocate(sizeof(*node->value));
        require(p, "(");
        parser_arguments(p, node->value, 0);
        node->value->range = consumed(p, range);
    } else if (take(p, "break")) {
        node->kind = BREAK;
    } else if (take(p, "continue")) {
        node->kind = CONTINUE;
    } else if (equal(p->token.text, "ReceiveResult")) {
        /* An immutable local keeps status proofs bound to a single delivery. */
        node->kind = DECLARE;
        node->type = parser_receive_result(p);
        node->token = parser_name(p, 1);
        if (!node->final_site) node->final_site = &node->token;
        if (!take(p, "=")) fail("ReceiveResult requires an initialized local");
        node->value = parse_expression(p, 1, 0);
    } else if (parser_current_type(p)) {
        Parser lookahead = *p;
        StructType *declared_enum = struct_for_type(parser_current_type(p));
        advance(&lookahead);
        if (declared_enum && declared_enum->enum_type &&
            equal(lookahead.token.text, ".")) {
            node->kind = INVOKE;
            node->value = parse_expression(p, 1, 0);
        } else {
            node->type = parser_type(p);
            StructType *declared = struct_for_type(node->type);
            if (declared && declared->callable_type) {
                node->token = parser_name(p, 0);
                callable_initializer(p, node);
            } else {
                node->kind = DECLARE;
                node->token = parser_name(p, 1);
                if (declared && declared->exception_type)
                    fail("exception values can only be bound in a catch clause");
                if (take(p, "="))
                    node->value = parse_expression(p, 1, 0);
            }
        }
    } else if (take(p, "return")) {
        node->kind = RETURN;
        if (!equal(p->token.text, ";"))
            node->value = parse_expression(p, 1, 0);
    } else if (equal(p->token.text, "transfer")) {
        /* Check the unsafe boundary before reporting a missing destination. */
        parse_expression(p, 1, 0);
        locate(node->token);
        fail("transfer is only supported for a native transfer parameter");
    } else if (equal(p->token.text, "await")) {
        node->kind = INVOKE;
        node->value = parse_expression(p, 1, 0);
    } else if (starts_owner(p)) {
        parse_object_local(p, node);
    } else {
        node->kind = INVOKE;
        node->value = parse_expression(p, 1, 0);
        if ((node->value->kind == VARIABLE || node->value->kind == FIELD ||
             node->value->kind == INDEX) && (equal(p->token.text, "=") || equal(p->token.text, "?" "?="))) {
            node->assign_if_absent = equal(p->token.text, "?" "?=");
            advance(p);
            node->kind = ASSIGN;
            node->token = node->value->token;
            node->destination = node->value;
            /* Index possible static stores, including nested closures and
               bodies that do not need generic discovery. Resolve owners later. */
            Expression *dest = node->destination;
            if (dest->kind == FIELD && !dest->weak_access && dest->left->kind == VARIABLE &&
                !equal(dest->left->token.text, "this")) {
                Module *module = p->unit->module;
                FieldWrite *write = allocate(sizeof(*write));
                *write = (FieldWrite){dest, module->field_writes};
                module->field_writes = write;
            }
            node->value = parse_expression(p, 1, 0);
        }
    }
    if ((node->kind == BREAK || node->kind == CONTINUE) && p->token.kind == NAME) {
        node->loop_label = allocate(sizeof(Token));
        *node->loop_label = parser_name(p, 0);
    }
    if (node->final_site) node->token.final_decl = 1;
    if (node->final_site && (node->kind != DECLARE || !node->value || !parser_has_prefix(node->token.text, 'v'))) {
        locate(*node->final_site);
        fail("final requires an initialized v_ value local");
    }
    if (node->kind != BLOCK && node->kind != IF && node->kind != WHILE &&
        node->kind != FOR_IN && node->kind != TRY && node->kind != SWITCH)
        require(p, ";");
    node->range = consumed(p, range);
    return node;
}

/* Replay from a complete parser snapshot. Never interpret punctuation
   inside comments, literals or a nested block as a statement boundary. */
static void synchronize_statement(Parser *p) {
    size_t braces = 0;
    while (p->token.kind != END) {
        if (equal(p->token.text, "}")) {
            if (!braces) compiler_stop();
            --braces;
            advance(p);
            if (!braces) return;
        } else if (!braces && take(p, ";")) {
            return;
        } else {
            if (equal(p->token.text, "{")) ++braces;
            advance(p);
        }
    }
    compiler_stop();
}

/* A damaged block is diagnostic-only. Discard the entire build before
   returning any partial tree to its caller or starting semantic passes. */
static Statement *checked_block(Parser *p, int depth, DiagnosticReport *report) {
    Statement *body = NULL, **tail = &body;
    size_t before = report->count;
    while (!take(p, "}")) {
        Parser start = *p;
        Statement *node = try_statement(p, depth + 1, parser_statement);
        if (!node) {
            *p = start;
            synchronize_statement(p);
            if (p->token.kind == END) compiler_stop();
            continue;
        }
        *tail = node;
        tail = &node->next;
    }
    if (report->count != before) compiler_stop();
    return body;
}

typedef struct LoopName {
    Token *name;
    const struct LoopName *outer;
} LoopName;

/* Each function, including a lambda, parses its own depth-zero block.
   Resolve even unreachable jumps before analysis or iterator expansion. */
typedef struct JumpScope { int loops, switches, handlers, cleanup; } JumpScope;

static void resolve_loop_names(Statement *s, const LoopName *outer, JumpScope jumps) {
    for (; s; s = s->next) {
        LoopName loop = {s->loop_label, outer};
        const LoopName *scope = outer;
        if (s->loop_label) {
            const LoopName *match = outer;
            while (match && !equal(match->name->text, s->loop_label->text))
                match = match->outer;
            if (s->kind == BREAK || s->kind == CONTINUE) {
                if (!match) {
                    locate(*s->loop_label);
                    fail("no enclosing loop labeled '%s' in this jump scope", s->loop_label->text);
                }
                semantic_observe(MEO_SEMANTIC_LABEL_REFERENCE, s->loop_label,
                                 INVALID, match->name, NULL);
                s->loop_label = match->name;
            } else {
                if (match) {
                    locate(*s->loop_label);
                    fail("duplicate active loop label '%s'", s->loop_label->text);
                }
                semantic_observe(MEO_SEMANTIC_LABEL_DECLARATION, s->loop_label,
                                 INVALID, s->loop_label, NULL);
                scope = &loop;
            }
        }
        if (s->kind == BREAK || s->kind == CONTINUE) {
            locate(s->token);
            if (!jumps.loops && (s->kind == CONTINUE || !jumps.switches)) {
                if (jumps.cleanup) fail("break and continue cannot exit a finally block");
                fail("'%s' requires an enclosing %s", s->kind == CONTINUE ? "continue" : "break",
                     s->kind == CONTINUE ? "loop" : "loop or switch");
            }
        } else if (s->kind == RETHROW && !jumps.handlers) {
            locate(s->token);
            fail("rethrow is only permitted inside a catch clause");
        } else if (s->kind == RETURN && jumps.cleanup) {
            locate(s->token);
            fail("return is not permitted inside a finally block");
        }
        JumpScope body = jumps;
        if (s->kind == WHILE || s->kind == FOR_IN) ++body.loops;
        resolve_loop_names(s->body, scope, body);
        resolve_loop_names(s->alternative, outer, jumps);
        JumpScope arm_scope = jumps;
        ++arm_scope.switches;
        for (SwitchArm *arm = s->switch_arms; arm; arm = arm->next)
            resolve_loop_names(arm->body, outer, arm_scope);
        JumpScope handler = jumps;
        ++handler.handlers;
        for (CatchClause *c = s->catches; c; c = c->next)
            resolve_loop_names(c->body, outer, handler);
        resolve_loop_names(s->finally_body, NULL, (JumpScope){.handlers=jumps.handlers, .cleanup=1});
    }
}

Statement *parser_block(Parser *p, int depth) {
    Statement *body = NULL;
    Statement **statement = &body;
    if (depth > 256)
        fail("block nesting limit exceeded");
    require(p, "{");
    if (meo_context->report) body = checked_block(p, depth, meo_context->report);
    else while (!take(p, "}")) {
        *statement = parser_statement(p, depth + 1);
        statement = &(*statement)->next;
    }
    if (!depth) resolve_loop_names(body, NULL, (JumpScope){0});
    return body;
}

static void parse_try(Parser *p, Statement *node, int depth) {
    CatchClause **tail = &node->catches;
    node->kind = TRY;
    node->body = parser_block(p, depth + 1);
    while (take(p, "catch")) {
        CatchClause *clause = allocate(sizeof(*clause));
        if (take(p, "(")) {
            Token name = parser_named_type(p);
            clause->type_name = name;
            StructType *exception = intern_struct(name);
            exception->catch_use = name;
            if (exception->defined && !exception->exception_type) {
                locate(name);
                fail("catch type '%s' is not an exception", name.text);
            }
            clause->binding = parser_name(p, 0);
            if (!parser_has_prefix(clause->binding.text, 'v')) {
                locate(clause->binding);
                fail("exception binding '%s' requires a v_ name", clause->binding.text);
            }
            require(p, ")");
        } else {
            clause->catch_all = 1;
        }
        if (*tail && (*tail)->catch_all) {
            locate(node->token);
            fail("universal catch must be the last catch clause");
        }
        clause->body = parser_block(p, depth + 1);
        *tail = clause;
        tail = &clause->next;
        if (clause->catch_all)
            break;
    }
    int has_finally = take(p, "finally");
    if (has_finally)
        node->finally_body = parser_block(p, depth + 1);
    if (!node->catches && !has_finally) {
        locate(node->token);
        fail("try requires at least one catch or finally block");
    }
}
