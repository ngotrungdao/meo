#include "sema_internal.h"
#include "core/bit_result.h"
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Module declarations share the existing name, import and reachability
   indexes. The cache belongs to the declaration's compilation arena. */
void resolve_final_read(Expression *e) {
    if (!meo_context->has_module_finals || !e || e->kind != VARIABLE ||
        !e->token.text || (!e->token.qualified && find_local(e->token.text))) return;
    Function *f = find_function_with_arity(e->token, 0);
    if (!f || !f->module_final) return;
    require_visible(e->token, f->exported);
    e->kind = CALL;
    e->final_read = 1;
    e->specialization = f;
}

static FinalValue evaluate(Expression *, Type, unsigned, int);

/* A count is its own numeric expression. Preserve the type of a named
   constant inside arithmetic, including when the literal appears first. */
static FinalValue folded_count(Expression *count, unsigned depth) {
    Type type = hint(count);
    return evaluate(count, type, depth, 1);
}

static FinalValue definition(Token use, unsigned depth) {
    Function *f = find_function_with_arity(use, 0);
    locate(use);
    if (!f || !f->module_final)
        fail("expected a module final value for '%s'", use.text);
    require_visible(use, f->exported);
    if (f->final_state) {
        /* Only active definitions have a depth. Expression nodes between
           references can leave gaps in this sequence. */
        Function **chain = allocate(258 * sizeof(*chain));
        memset(chain, 0, 258 * sizeof(*chain));
        for (Function *p = meo_context->functions; p; p = p->next)
            if (p->final_state >= f->final_state && p->final_state <= 257)
                chain[p->final_state] = p;
        char path[320] = {0};
        size_t used = 0;
        for (int i = f->final_state; i <= 257; ++i) {
            if (!chain[i]) continue;
            size_t len = strlen(chain[i]->name.text);
            if (len + 4 >= sizeof(path) - used) break;
            memcpy(path + used, chain[i]->name.text, len);
            memcpy(path + used + len, " -> ", 4);
            used += len + 4;
        }
        fail("cyclic final dependency: %s%s declared at %s:%d", path, use.text, f->name.path, f->name.line);
    }
    if (!f->constant) {
        f->final_state = (int)depth + 1;
        FinalValue value = evaluate(f->body->value, f->type, depth + 1, 1);
        /* Keep the declared slot type even for a present literal.
           A null literal records absence independently of payload bits. */
        value.type = f->type;
        f->constant = allocate(sizeof(value));
        *f->constant = value;
        f->final_state = 0;
    }
    return *f->constant;
}

uint32_t character_literal_value(const char *text) {
    const unsigned char *cursor = (const unsigned char *)text + 1;
    if (*cursor == '\\') {
        switch (*++cursor) {
        case 'n': return 0x0a;
        case 'r': return 0x0d;
        case 't': return 0x09;
        case '\\': return 0x5c;
        case '\'': return 0x27;
        default: fatal_error("internal error: invalid character escape");
        }
    }
    uint32_t value = *cursor++;
    if (value >= 0xc2 && value <= 0xdf) {
        value &= 0x1f;
        value = (value << 6) | (*cursor++ & 0x3f);
    } else if (value >= 0xe0 && value <= 0xef) {
        value &= 0x0f;
        value = (value << 6) | (*cursor++ & 0x3f);
        value = (value << 6) | (*cursor++ & 0x3f);
    } else if (value >= 0xf0) {
        value &= 0x07;
        value = (value << 6) | (*cursor++ & 0x3f);
        value = (value << 6) | (*cursor++ & 0x3f);
        value = (value << 6) | (*cursor++ & 0x3f);
    }
    return value;
}

static FinalValue integer(Type t, uint64_t n) {
    if (t == CHAR4 && (n > 0x10ffff || (n >= 0xd800 && n <= 0xdfff)))
        fail("final char4 conversion requires a Unicode scalar");
    if ((t == TYPE_INT8 && (int64_t)n != (int8_t)n) ||
        (t == TYPE_INT16 && (int64_t)n != (int16_t)n) ||
        (t == TYPE_INT32 && (int64_t)n != (int32_t)n) ||
        (t == TYPE_UINT8 && n > UINT8_MAX) ||
        (t == TYPE_UINT16 && n > UINT16_MAX) ||
        (t == TYPE_UINT32 && n > UINT32_MAX))
        fail("final integer overflow for %s", type_name(t));
    return (FinalValue){.type=t, .bits=n};
}

static FinalValue arithmetic(Type t, char op, uint64_t x, uint64_t y) {
    if ((op == '/' || op == '%') && !y) fail("division by zero in final expression");
    if (t == TYPE_UINT64) {
        uint64_t n = 0;
        int overflow = op == '+' ? __builtin_add_overflow(x,y,&n) :
                       op == '-' ? __builtin_sub_overflow(x,y,&n) :
                       op == '*' ? __builtin_mul_overflow(x,y,&n) : 0;
        if (overflow) fail("final integer overflow");
        if (op == '/' || op == '%') n = op == '/' ? x / y : x % y;
        return integer(t, n);
    }
    int64_t a = (int64_t)x, b = (int64_t)y, n = 0;
    int overflow = op == '+' ? __builtin_add_overflow(a,b,&n) :
                   op == '-' ? __builtin_sub_overflow(a,b,&n) :
                   op == '*' ? __builtin_mul_overflow(a,b,&n) : 0;
    if (overflow || (op == '/' && a == INT64_MIN && b == -1)) fail("final integer overflow");
    if (op == '/') n = a / b;
    if (op == '%') n = b == -1 ? 0 : a % b;
    return integer(t, (uint64_t)n);
}

static FinalValue real_value(Type t, double x) {
    if (t == FLOAT32) x = (float)x;
    if (!isfinite(x)) fail("non-finite final floating point value");
    return (FinalValue){.type=t, .real=x};
}

static FinalValue evaluate(Expression *e, Type expected, unsigned depth, int live) {
    locate(e->token);
    if (depth > 256) fail("final expression nesting limit exceeded");
    Type t = base_value_type(expected);
    const char *op = e->token.text;
    if (e->kind == VARIABLE || e->final_read) {
        FinalValue v = definition(e->token, depth);
        if (expected && v.type != expected && v.type != t)
            fail("final expression requires %s", type_name(expected));
        return v;
    }
    if (e->kind == LITERAL) {
        if (e->token.kind == NUMBER) {
            if (!t) t = strpbrk(op, ".eE") ? FLOAT : INTEGER;
            errno = 0;
            if (is_float_type(t)) {
                double x = t == FLOAT32 ? (double)strtof(op, NULL) : strtod(op, NULL);
                if (errno == ERANGE && !x) fail("final floating point literal out of range");
                return real_value(t, x);
            }
            if (!is_integer_type(t) || strpbrk(op, ".eE")) fail("invalid final number for %s", type_name(t));
            uint64_t n;
            if (!integer_literal_fits(op, t == TYPE_UINT64 ? TYPE_UINT64 : INTEGER, 0, &n))
                fail("final integer literal out of range");
            return integer(t, n);
        }
        if ((!t || t == BOOL) && (equal(op, "true") || equal(op, "false")))
            return integer(BOOL, equal(op, "true"));
        if ((!t || t == CHAR4) && e->token.kind == CHARACTER)
            return (FinalValue){.type=CHAR4, .bits=character_literal_value(op), .literal=e};
        if ((t == TEXT && e->token.kind == STRING) ||
            (has_nullable_storage(expected) && equal(op, "null")))
            return (FinalValue){.type=expected, .literal=e};
    }
    if (!t && e->kind == FIELD && e->left && e->left->kind == VARIABLE) {
        StructType *owner = find_struct(e->left->token);
        if (owner && owner->enum_type) t = owner->type;
    }
    StructType *record = struct_for_type(t);
    if (record && record->enum_type && e->kind == FIELD && e->left && e->left->kind == VARIABLE) {
        if (find_struct(e->left->token) != record)
            fail("final expression requires enum '%s'", record->name.text);
        require_visible(e->left->token, record->exported);
        EnumMember *member = find_enum_member(record, op);
        if (!member) fail("unknown final enum member '%s'", op);
        return integer(t, member->value);
    }
    if (record && !record->enum_type && !record->exception_type &&
        !record->callable_type && e->kind == CALL && find_struct(e->token) == record) {
        Expression *a = e->arguments;
        for (Binding *field = record->fields; field; field = field->next) {
            if (!a || a->argument_label || field->list_type || field->type == WEAK ||
                field->type == EMBEDDED || field->native_field_count || is_native_pointer(field->type))
                fail("expected positional constant-compatible struct fields");
            evaluate(a, field->type, depth+1, live);
            a = a->next;
        }
        if (a) fail("extra final struct argument");
        return (FinalValue){.type=t, .literal=e};
    }
    if (e->kind == METHOD && !strncmp(op, "to", 2) && !equal(op, "toString")) {
        require_conversion_syntax(e);
        FinalValue source = evaluate(e->left, INVALID, depth+1, live);
        Type target = primitive_method_result(e, source.type);
        locate(e->token);
        if ((!is_numeric_type(source.type) && source.type != CHAR4) ||
            (!is_numeric_type(target) && target != CHAR4) || (t && target != t))
            fail("expected a checked numeric final conversion");
        if (!live) return (FinalValue){.type=target};
        if (is_float_type(target)) {
            if (is_float_type(source.type)) return real_value(target, source.real);
            if (source.type == TYPE_UINT64)
                return real_value(target, target == FLOAT32 ? (double)(float)source.bits : (double)source.bits);
            int64_t n = (int64_t)source.bits;
            return real_value(target, target == FLOAT32 ? (double)(float)n : (double)n);
        }
        uint64_t n = source.bits;
        int positive = target == CHAR4 || (target >= TYPE_UINT8 && target <= TYPE_UINT64);
        if (is_float_type(source.type)) {
            double x = trunc(source.real);
            if (positive ? x < 0 || x >= 0x1p64 : x < -0x1p63 || x >= 0x1p63)
                fail("final numeric conversion out of range");
            n = positive ? (uint64_t)x : (uint64_t)(int64_t)x;
        } else if ((source.type == TYPE_UINT64 && !positive && n > INT64_MAX) ||
                   (source.type != TYPE_UINT64 && positive && (int64_t)n < 0)) {
            fail("final numeric conversion out of range");
        }
        return integer(target, n);
    }
    if (e->kind == LOGICAL_NOT && (!t || t == BOOL))
        return integer(BOOL, !evaluate(e->left, BOOL, depth+1, live).bits);
    if (e->kind == NEGATE && equal(op, "-")) {
        if (!t) t = has_fractional_literal(e) ? FLOAT : INTEGER;
        if (is_integer_type(t) && t != TYPE_UINT64 && e->left->kind == LITERAL &&
            e->left->token.kind == NUMBER && !strpbrk(e->left->token.text, ".eE")) {
            uint64_t n;
            if (!integer_literal_fits(e->left->token.text, INTEGER, 1, &n))
                fail("final integer literal out of range");
            return integer(t, 0-n);
        }
        FinalValue a = evaluate(e->left, t, depth+1, live);
        if (is_float_type(t)) return real_value(t, -a.real);
        if (is_integer_type(t)) return arithmetic(t, '-', 0, live ? a.bits : 0);
    }
    if ((e->kind == NEGATE || e->kind == BINARY) && bit_operator(op)) {
        FinalValue x = evaluate(e->left, t, depth+1, live);
        BitLayout layout = bit_layout(x.type, op);
        int shift = shift_operator(op);
        uint64_t y = 0, result;
        if (e->kind == BINARY) {
            FinalValue rhs = shift ? folded_count(e->right, depth+1)
                                   : evaluate(e->right, x.type, depth+1, live);
            if (shift) bit_layout(rhs.type, op);
            y = rhs.bits;
        }
        locate(e->token);
        if (!fixed_width_bit_result(*op, x.bits, y, layout.width, layout.sign, layout.mask, &result))
            fail("invalid shift count for %s", type_name(x.type));
        return integer(x.type, result);
    }
    if (e->kind == BINARY) {
        if (short_circuit(e) && (!t || t == BOOL)) {
            int a = !!evaluate(e->left, BOOL, depth+1, live).bits;
            int take = *op == '|' ? !a : a;
            int b = !!evaluate(e->right, BOOL, depth+1, live && take).bits;
            return integer(BOOL, take ? b : a);
        }
        if (comparison(op) && (!t || t == BOOL)) {
            Type want = has_fractional_literal(e) ? FLOAT : INVALID;
            int equality = equal(op, "==") || equal(op, "!=");
            if (e->left->kind == VARIABLE || e->left->final_read)
                want = definition(e->left->token, depth).type;
            if (e->right->kind == VARIABLE || e->right->final_read) {
                Type other = definition(e->right->token, depth).type;
                if (!has_nullable_storage(want)) want = other;
            }
            FinalValue a = evaluate(e->left, want, depth+1, live);
            FinalValue b = evaluate(e->right, has_nullable_storage(want) ? want : a.type, depth+1, live);
            Type payload = base_value_type(a.type);
            StructType *enumeration = struct_for_type(payload);
            if (has_nullable_storage(want)) {
                if (!equality) fail("ordered comparison requires present operands");
                if (base_value_type(b.type) != payload) fail("incompatible final comparison");
                int absent_a = a.literal && is_null_literal(a.literal);
                int absent_b = b.literal && is_null_literal(b.literal);
                if (absent_a || absent_b)
                    return integer(BOOL, (absent_a == absent_b) == equal(op, "=="));
                a.type = b.type = payload;
            }
            if (equality && (payload == CHAR4 || (enumeration && enumeration->enum_type)))
                return integer(BOOL, (a.bits == b.bits) == equal(op, "=="));
            if (a.type == BOOL && (*op == '<' || *op == '>')) fail("ordered comparison requires numbers");
            if (!is_numeric_type(a.type) && a.type != BOOL) fail("unsupported final comparison");
            int order = is_float_type(a.type) ? (a.real>b.real)-(a.real<b.real) :
                        a.type == TYPE_UINT64 ? (a.bits>b.bits)-(a.bits<b.bits) :
                        ((int64_t)a.bits>(int64_t)b.bits)-((int64_t)a.bits<(int64_t)b.bits);
            return integer(BOOL, equal(op,"==") ? order == 0 : equal(op,"!=") ? order != 0 :
                           equal(op,"<") ? order < 0 : equal(op,"<=") ? order <= 0 :
                           equal(op,">") ? order > 0 : order >= 0);
        }
        if (!t) t = has_fractional_literal(e) ? FLOAT : INTEGER;
        if (is_numeric_type(t) && !op[1] && strchr("+-*/%", *op)) {
            FinalValue a = evaluate(e->left, t, depth+1, live);
            FinalValue b = evaluate(e->right, t, depth+1, live);
            locate(e->token);
            if (!live) return a;
            if (is_integer_type(t)) return arithmetic(t,*op,a.bits,b.bits);
            if (*op == '%') fail("modulo requires integers");
            if (t == FLOAT32) {
                float x = (float)a.real, y = (float)b.real;
                return real_value(t, *op == '+' ? x+y : *op == '-' ? x-y : *op == '*' ? x*y : x/y);
            }
            double x=a.real, y=b.real;
            return real_value(t, *op == '+' ? x+y : *op == '-' ? x-y : *op == '*' ? x*y : x/y);
        }
    }
    fail("module final requires a compile-time expression");
    return (FinalValue){0};
}

/* Reuse the module evaluator only for compile-time numeric operands.
   Never execute a call or inspect the current value of a local. */
static int constant_count(Expression *e) {
    if (e->final_read) return 1;
    if (e->kind == LITERAL) return e->token.kind == NUMBER;
    if (e->kind == NEGATE) return constant_count(e->left);
    if (e->kind == METHOD && !strncmp(e->token.text, "to", 2))
        return constant_count(e->left);
    return e->kind == BINARY && constant_count(e->left) && constant_count(e->right);
}

void check_shift_count(Expression *e, Type type) {
    if (!constant_count(e->right)) return;
    BitLayout layout = bit_layout(type, e->token.text);
    FinalValue count = folded_count(e->right, 0);
    uint64_t unused;
    locate(e->token);
    if (!fixed_width_bit_result(*e->token.text, 0, count.bits, layout.width, layout.sign, layout.mask, &unused))
        fail("invalid shift count for %s", type_name(type));
}

void validate_module_finals(void) {
    for (Function *f = meo_context->functions; f; f = f->next)
        if (f->module_final) definition(f->name, 0);
    for (StructType *s = meo_context->structs; s; s = s->next)
        for (Binding *field = s->fields; field; field = field->next) {
            if (!field->final_bound) continue;
            FinalValue v = definition(*field->final_bound, 0);
            size_t width = field->native_field_type == C_INT ? sizeof(int) : sizeof(uint8_t);
            locate(*field->final_bound);
            if (!is_integer_type(v.type) || !v.bits || v.bits > PTRDIFF_MAX / width)
                fail("C struct array bound requires a positive representable integer literal or final");
            field->native_field_count = (size_t)v.bits;
        }
}
