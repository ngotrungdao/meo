/* Intentional differences between storage, type arguments and escape. */
#include "sema/sema_internal.h"
#include <limits.h>

#define CAP(test) do { if (!(test)) { \
    fprintf(stderr, "capability check failed at %d\n", __LINE__); return 0; \
} } while (0)

static int symbol_and_storage(void *unused) {
    Module left = {.name = "m"}, right = {.name = "m"};
    left.package = &left;
    right.package = &right;
    SourceUnit first = {.module = &left}, second = {.module = &right};
    Token a = {NAME, "Item", 1, "m.meo", &first};
    Token b = {NAME, "Item", 1, "m.meo", &second};
    ImportSelection pick = {.name = a};
    ModuleImport alias = {.qualifier = "aliasName", .module = &left, .selections = &pick};
    SourceUnit client = {.imports = &alias};
    Token via = {NAME, "Item", 2, "app.meo", &client};
    via.qualified = imported_module(&client, "aliasName");
    CAP(same_declaration_name(a, via) && !same_declaration_name(b, via));
    via.qualified = selective_module(&client, "Item");
    StructType *one = intern_struct(a), *two = intern_struct(b);
    CAP(one != two && find_struct(via) == one && one->type != two->type);
    Function f = {.name = a}, g = {.name = b};
    f.next = &g;
    meo_context->functions = &f;
    CAP(find_function(via) == &f && find_function(b) == &g);
    bind_token(&a, INTEGER);
    Binding *original = find_local("Item");
    Binding parameter = {.name = "Item", .type = TEXT};
    Function lambda = {.parameters = &parameter};
    SemanticScope outer = enter_lambda_scope(&lambda);
    CAP(find_local("Item")->id == &parameter && find_local_declaration(&a) == original);
    restore_scope(outer);
    CAP(find_local("Item") == original && !find_local_declaration(&parameter));

    Type bases[] = {INTEGER, TYPE_INT8, TYPE_INT16, TYPE_INT32, TYPE_UINT8, TYPE_UINT16,
                    TYPE_UINT32, TYPE_UINT64, FLOAT, FLOAT32, BOOL, TEXT, CHAR4, one->type};
    for (size_t i = 0; i < sizeof bases / sizeof *bases; ++i) {
        Type base = bases[i], opt = nullable_type(base);
        CAP(!has_nullable_storage(base) && has_nullable_storage(opt));
        CAP(base_value_type(opt) == base && nullable_type(opt) == INVALID);
        CAP(value_relation(opt, base, 1) == VALUE_MATCH);
        CAP(value_relation(base, base, 1) == VALUE_NEEDS_PRESENCE);
        CAP(value_relation(base, VOID, 0) == VALUE_WRONG_TYPE);
        CAP(value_type_candidate(base) && value_type_candidate(opt));
        CAP(value_list_type(base) != value_list_type(opt));
        CAP(list_element_type(value_list_type(opt)) == opt);
        CAP(collection_shape(value_list_type(base), NULL).members[0].type == base);
    }
    CAP(nullable_type(one->type) == -one->type && nullable_structure(-one->type) == one);
    CAP(!nullable_structure(INT_MIN) && nullable_type(WEAK) == INVALID);
    two->callable_type = 1;
    CAP(nullable_type(two->type) == INVALID && !isolate_value(two->type));
    CAP(!value_type_candidate(NATIVE_PTR) && !isolate_value(NATIVE_PTR));
    CAP(isolate_value(TEXT) && !isolate_value(WEAK));
    uint64_t magnitude;
    double number;
    CAP(integer_literal_fits("9223372036854775808", INTEGER, 1, &magnitude));
    CAP(!integer_literal_fits("9223372036854775808", INTEGER, 0, &magnitude));
    CAP(integer_literal_fits("18446744073709551615", TYPE_UINT64, 0, &magnitude));
    CAP(!integer_literal_fits("18446744073709551616", TYPE_UINT64, 0, &magnitude));
    CAP(!integer_literal_fits("1", TYPE_UINT8, 1, &magnitude));
    CAP(float_literal_fits("1.4e-45", FLOAT32, &number) && number > 0);
    CAP(!float_literal_fits("1e-100", FLOAT32, &number));
    CAP(!float_literal_fits("1e100", FLOAT32, &number));
    CAP(float_literal_fits("1e100", FLOAT, &number));
    TypeArgument message = {.type = one->type};
    StructType sender = {.endpoint_message = &message, .sender = 1};
    CAP(channel_blocks(&sender, "send") && !channel_blocks(&sender, "trySend"));
    sender.sender = 0;
    CAP(channel_blocks(&sender, "receive") && !channel_blocks(&sender, "tryReceive"));
    int list = value_list_type(-one->type);
    int nested = reference_list_type(EMBEDDED, list), weak = reference_list_type(WEAK, list);
    CAP(nested != weak && nested_list_child(nested) == list && nested_list_child(weak) == list);
    CAP(!weak_list(nested) && weak_list(weak) && reference_list_type(WEAK, list) == weak);
    MapType map = {.key = TEXT, .value = EMBEDDED, .value_collection = nested};
    int tag = intern_map_type(map);
    CAP(tag < 0 && tag == intern_map_type(map) && collection_shape(tag, NULL).count == 2);
    CAP(!(reference_traits(tag, RT_NONE).capabilities & REF_INDEX_WRITE));
    CAP(reference_traits(list, RT_NONE).capabilities & REF_INDEX_WRITE);
    CAP(reference_traits(intern_map_type((MapType){.key = INTEGER, .value = VOID}), RT_NONE).kind == REF_SET);
    MapType snapshot = {.key = TEXT, .value = EMBEDDED, .value_collection = value_list_type(INTEGER)};
    require_record_field(&(Binding){.type = EMBEDDED, .list_type = intern_map_type(snapshot)});

    Class parent = {0}, child = {.base = &parent};
    Binding source = {.type = WEAK, .class_type = &child};
    CAP(weak_source_compatible(&source, &parent, LIST_NONE));
    source.list_type = LIST_WEAK;
    CAP(!weak_source_compatible(&source, &parent, LIST_WEAK));
    CAP(weak_source_compatible(&source, &child, LIST_WEAK));
    TypeArgument slot = {.type = OBJECT, .class_type = &child, .list_type = LIST_WEAK};
    CAP(argument_matches(&slot, OBJECT, &child, LIST_WEAK));
    CAP(!argument_matches(&slot, OBJECT, &parent, LIST_WEAK));
    CAP(!same_signature_type(WEAK, &parent, WEAK, &child));
    return 1;
}

typedef struct { DiagnosticReport report; int operation; } Denied;

static int denied_capability(void *data) {
    Denied *request = data;
    meo_context->report = &request->report;
    Binding local = {.name = "testOwner", .type = OBJECT};
    Function lambda = {0};
    StructType *value;
    switch (request->operation) {
    case 0: require_value_binding(&local); break;
    case 1: require_reassignable(&local); break;
    case 2: require_record_field(&(Binding){.type = EMBEDDED, .list_type = LIST_EMBED}); break;
    case 3:
        local.runtime_type = RT_NATIVE_RESOURCE;
        local.resource_mode = RESOURCE_READ;
        require_resource_transfer(&local, "owner required");
        break;
    case 4: require_capture(&lambda, &local, &local.declaration); break;
    case 5:
        lambda.isolate_body = 1;
        local.type = WEAK;
        require_capture(&lambda, &local, &local.declaration);
        break;
    case 6:
        value = intern_struct((Token){NAME, "Opaque"});
        value->native_opaque = value->defined = 1;
        validate_library_abi_type(value->type, "result", 1);
        break;
    case 7: validate_return_ownership(&(Expression){.kind = LAMBDA}); break;
    case 8: value_list_type(INT_MIN); break;
    }
    return 1;
}

static int check_capabilities(void) {
    CAP(compiler_with_context(symbol_and_storage, NULL) && clean());
    const char *errors[] = {"strong owner", "cannot reassign", "record fields support only value", "cannot transfer",
                            "cannot capture strong", "isolate capture", "C export result",
                            "closures cannot be returned", "exceeds tag range"};
    for (size_t i = 0; i < sizeof errors / sizeof *errors; ++i) {
        Denied request = {.operation = (int)i};
        CAP(!compiler_with_context(denied_capability, &request) && clean());
        CAP(request.report.count == 1 && strstr(request.report.entries[0].message, errors[i]));
        CAP(request.report.entries[0].severity == (i == 8 ? DIAG_FATAL : DIAG_ERROR));
    }
    return 1;
}
#undef CAP
