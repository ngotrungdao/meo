"""Private C call plans. Only typed parameters and closed projections reach a call.

The input is author data, never an expression parsed out of a C header.
Clang checks each reviewed prototype against the actual configured provider.
"""
import re

from native_contracts import require
from native_types import IDENT


TYPE = re.compile(r"(?:const )?(?:(?:struct|enum|unsigned|signed) )?[a-zA-Z_]\w*(?: \*)?", re.ASCII)
KEYWORDS = set(("auto break case char const continue default do double else enum extern float for goto if "
                "inline int long register restrict return short signed sizeof static struct switch typedef "
                "union unsigned void volatile while").split())


def name(key):
    require(isinstance(key, str) and IDENT.fullmatch(key) and key not in KEYWORDS
            and not key.startswith(("__", "meo_arg_")), f"invalid identifier {key!r}")
    return key


def signature(text):
    require(isinstance(text, str) and text.endswith(")") and text.count("(") == 1,
            "expected a fixed prototype")
    result, args = text[:-1].split("(")
    result = result.rstrip()
    types = [] if args == "void" else args.split(", ")
    require(all(TYPE.fullmatch(t) for t in [result, *types]) and "void" not in types,
            f"unsupported C prototype {text}")
    return result, types


def constant(value):
    require(type(value) is int and -(2**31) <= value < 2**31, "expected a checked int constant")
    return "(-2147483647 - 1)" if value == -(2**31) else str(value)


class CallPlan:
    """Emit a reviewed, signature-checked header in the package author's workspace."""

    def __init__(self, signatures):
        self.api = {name(k): signature(v) for k, v in signatures.items()}
        self.lines = ["#include <limits.h>", "#include <stdlib.h>", "#include <string.h>"]
        self.names = set()
        for symbol, prototype in sorted(signatures.items()):
            self.lines.append(f'_Static_assert(__builtin_types_compatible_p(__typeof__({symbol}), '
                              f'{prototype}), "review {symbol}");')

    def function(self, symbol):
        require(name(symbol) in self.api, f"missing reviewed dependency {symbol}")
        return self.api[symbol]

    def emit(self, local, params, result, body, public=False):
        require(name(local) not in self.names and local not in self.api, f"duplicate operation {local}")
        self.names.add(local)
        args = ", ".join(f"{t} {k}" for k, t, role in params) or "void"
        proto = f"{result} {local}({args})"
        self.lines += [("" if public else "static ") + proto + " {",
                       *("    " + line for line in body), "}"]
        return proto + ";"

    def wrapper(self, local, symbol, params, args, *, public=False, result=None,
                nullable=(), trace=None, repeat=None, lifetime=None):
        native, _ = self.function(symbol)
        for key, _, role in params:
            if role == "consume":
                require(native == "void" and args.count(key) == 1, "consumption needs a single void call")
        require((native.endswith("*") and lifetime in ("borrow", "parent", "owned"))
                or (not native.endswith("*") and lifetime is None),
                f"{local}: specify the native result lifetime")
        output = native
        if result == "int":
            require(not native.endswith("*") and native != "void", "expected integer result")
            output = "int"
        elif result is not None:
            require(isinstance(result, tuple) and len(result) == 2 and result[0] == "store"
                    and native.startswith("struct ") and not native.endswith("*"), "invalid result destination")
            output = "void"
        # Internal void functions have contract preconditions. A violation must
        # never look like a successful call. Fallible constructors return NULL.
        p = Projection(self, params, "abort();", repeat)
        expr = p.call(symbol, args, nullable)
        body = p.checks
        if trace:
            hook, step = trace
            body.append(f"{name(hook)}({name(step)});")
        if repeat is not None:
            require(native == "void", "only void calls can repeat")
            body.append(f"for (int meo_arg_i = 0; meo_arg_i < {repeat}; ++meo_arg_i) {expr};")
        elif result == "int" and native != "int":
            body += ["int meo_arg_result;",
                     f"if (__builtin_add_overflow({expr}, 0, &meo_arg_result)) abort();",
                     "return meo_arg_result;"]
        elif result is not None and result != "int":
            body.append(f"{p.receiver()}->{name(result[1])} = {expr};")
        else:
            body.append(("" if output == "void" else "return ") + expr + ";")
        return self.emit(local, params, output, body, public)

    def construct(self, local, params, factory, steps, *, ownership, release=None, rollback=None):
        """Stage a nullable child. A successful adoption changes its only cleanup path."""
        require(all(role in ("receiver", "value", "copy") for _, _, role in params),
                "construction requires value inputs, receiver or a copied label lifetime")
        p = Projection(self, params, "return NULL;", None)
        symbol, args = factory
        child, _ = self.function(symbol)
        require(child.endswith(" *") and not child.startswith("const ") and child != "void *",
                "factory must return a nullable mutable child")
        require(ownership in ("independent", "parent"), "ambiguous factory ownership")
        adopted = ownership == "parent"
        if adopted:
            require(p.receiver() in args, "parent missing from factory")
        require(adopted == (release is None), "independent child requires a single direct release")
        start = p.call(symbol, args)
        p.types["child"] = (child, "child")
        body = [f"{child} child = {start};", "if (!child) return NULL;"]

        def cleanup(hook, operands):
            require(hook is not None and self.function(hook)[0] == "void",
                    "missing non-failing release or parent rollback")
            return p.call(hook, operands) + ";"

        drop = None if adopted else cleanup(release, ["child"])
        undo = cleanup(rollback, [p.receiver(), "child"]) if rollback else None
        for phase, target, inputs in steps:
            require(phase in ("set", "adopt") and "child" in inputs, "expected a child operation")
            status, _ = self.function(target)
            require(status in ("void", "int"), "expected void or nonzero success")
            if phase == "adopt":
                require(not adopted and p.receiver() in inputs and status == "int",
                        "adoption requires a parent and nonzero transfer")
            expr = p.call(target, inputs)
            if status == "void":
                body.append(expr + ";")
            else:
                on_error = undo if adopted else drop
                require(on_error, f"{target}: missing parent rollback after adoption")
                body += [f"if (!{expr}) {{", f"    {on_error}", "    return NULL;", "}"]
            if phase == "adopt":
                adopted = True
        require(adopted or not rollback, "rollback without parent adoption")
        return self.emit(local, params, child, p.checks + body + ["return child;"])

    def render(self):
        return "\n".join(self.lines) + "\n"


class Projection:
    """Preflight all external arguments before the first acquiring call."""

    def __init__(self, plan, params, fail, repeat):
        self.plan, self.fail, self.repeat = plan, fail, repeat
        self.types, self.checks = {}, []
        self.parent = None
        require(repeat is None or (type(repeat) is int and 1 <= repeat <= 1024), "invalid repeat bound")
        pointers = []
        for k, t, role in params:
            require(name(k) not in self.types and k != "child", f"duplicate or reserved parameter {k}")
            require(isinstance(t, str) and TYPE.fullmatch(t) and t != "void", f"{k}: invalid parameter type")
            if t.endswith("*"):
                require(role in ("receiver", "borrow", "copy", "consume", "provider") and
                        (role != "copy" or t == "const char *"), f"{k}: ambiguous pointer lifetime")
                if role == "receiver":
                    require(not self.parent and not t.startswith("const "), "duplicate or const receiver")
                    self.parent = k
                self.guard(f"!{k}")
                for other in pointers:
                    self.guard(f"(const void *){k} == (const void *){other}")
                pointers.append(k)
            else:
                require(role == "value", f"{k}: expected value")
            self.types[k] = t, role

    def guard(self, condition):
        self.checks.append(f"if ({condition}) {self.fail}")

    def receiver(self):
        require(self.parent, "missing receiver")
        return self.parent

    def parameter(self, key):
        require(name(key) in self.types, f"missing parameter {key}")
        return self.types[key]

    def call(self, symbol, args, nullable=()):
        _, targets = self.plan.function(symbol)
        require(len(args) == len(targets), f"{symbol}: argument count mismatch")
        require(all(type(i) is int and 0 <= i < len(args) and targets[i].endswith("*")
                    for i in nullable), f"{symbol}: invalid nullable slot")
        rendered = []
        for i, (arg, target) in enumerate(zip(args, targets)):
            try:
                value = self.operand(arg, target, i in nullable)
                if target.endswith("*") and value != "NULL":
                    require(value not in rendered, "overlapping pointer operands")
                    if isinstance(arg, tuple) and arg[0] in ("address", "field"):
                        for prev in args[:i]:
                            if isinstance(prev, tuple) and prev[0] in ("address", "field") and prev[1] == arg[1]:
                                # Prove disjoint array elements. Dynamic indices can coincide.
                                require(len(arg) == len(prev) == 3 and type(arg[2]) is type(prev[2]) is int
                                        and arg[2] != prev[2], "ambiguous field alias")
                rendered.append(value)
            except ValueError as e:
                raise ValueError(f"{symbol} argument {i + 1}: {e}") from e
        return f"{symbol}({', '.join(rendered)})"

    def fixed(self, expr, target):
        require(not target.endswith("*"), "integer constant used as pointer")
        self.checks.append(f'_Static_assert((({target})({expr}) < 0) == (({expr}) < 0) && '
                           f'({target})({expr}) == ({expr}), "constant out of range");')
        return expr

    def operand(self, arg, target, nullable):
        if isinstance(arg, str):
            t, _ = self.parameter(arg)
            require(t == target, f"{arg}: expected {target}, got {t}")
            return arg
        if type(arg) is int:
            if target == "float":
                require(abs(arg) <= 2**24, "inexact float constant")
            return self.fixed(constant(arg), target)
        require(isinstance(arg, tuple) and arg, "expected a reviewed operand")
        op, *parts = arg
        if op == "omit" and not parts:
            require(nullable, "omission requires a nullable output or handle")
            return "NULL"
        if op == "literal" and len(parts) == 1:
            require(target == "const char *" and isinstance(parts[0], str)
                    and re.fullmatch("[A-Za-z0-9 _.-]+", parts[0]), "invalid fixed label")
            return '"' + parts[0] + '"'
        if op == "flags" and parts:
            return self.fixed(" | ".join(map(name, parts)), target)
        if op == "function" and len(parts) == 1:
            self.plan.function(parts[0])
            self.checks.append(f'_Static_assert(__builtin_types_compatible_p(__typeof__(&{parts[0]}), '
                               f'{target}), "callback type mismatch");')
            return parts[0]
        if op == "choose" and len(parts) == 3:
            key, yes, no = parts
            require(self.parameter(key)[0] == "int", "expected integer condition")
            self.guard(f"{key} != 0 && {key} != 1")
            return f"({key} ? {self.fixed(name(yes), target)} : {self.fixed(name(no), target)})"
        if op in ("length", "narrow"):
            require(len(parts) == (3 if op == "length" else 1), "invalid conversion")
            key = parts[0]
            t, role = self.parameter(key)
            require(not target.endswith("*") and role != "child", "invalid conversion dependency")
            slot = f"meo_arg_{len(self.checks)}"
            if op == "length":
                require(t == "const char *" and parts[1] == "bytes" and type(parts[2]) is int
                        and 0 < parts[2] <= 2147483647, "expected bounded text length in bytes")
                self.checks.append(f"size_t {slot}_bytes = strlen({key});")
                self.guard(f"{slot}_bytes > {parts[2]}")
                key = slot + "_bytes"
            else:
                require(t in ("int", "int64_t"), "expected checked integer input")
            self.checks.append(f"{target} {slot};")
            self.guard(f"__builtin_add_overflow({key}, 0, &{slot})")
            return slot
        if op in ("field", "address", "capacity") and len(parts) in (1, 2):
            field = f"{self.receiver()}->{name(parts[0])}"
            if op == "capacity" or len(parts) == 2:
                self.checks.append(f'_Static_assert(!__builtin_types_compatible_p(__typeof__({field}), '
                                   f'__typeof__(&{field}[0])), "expected fixed array");')
            if op == "capacity":
                require(len(parts) == 1 and target == "int", "invalid byte capacity")
                return self.fixed(f"sizeof {field}", target)
            if len(parts) == 2:
                index = parts[1]
                extent = f"(sizeof {field} / sizeof {field}[0])"
                if type(index) is int:
                    require(0 <= index < 2**31, "invalid index")
                    self.checks.append(f'_Static_assert({index} < {extent}, "array index out of bounds");')
                elif index == "each":
                    require(self.repeat, "missing repeat bound")
                    self.checks.append(f'_Static_assert({self.repeat} <= {extent}, "repeat out of bounds");')
                    index = "meo_arg_i"
                else:
                    require(self.parameter(index)[0] == "int", "expected integer index")
                    self.guard(f"{index} < 0 || (size_t){index} >= {extent}")
                field += f"[{index}]"
            if op == "address":
                require(target.endswith("*"), "expected a pointer destination")
                field = "&" + field
            # Check the selected type before assignment can apply a narrowing
            # conversion. Permit array decay and adding const to a pointee.
            sample = field.replace("[meo_arg_i]", "[0]")
            actual = f"__typeof__(((void)0, {sample}))"
            checks = [f"__builtin_types_compatible_p({actual}, {target})"]
            if target.startswith("const ") and target.endswith("*"):
                checks.append(f"__builtin_types_compatible_p({actual}, {target[6:]})")
            self.checks.append(f'_Static_assert({" || ".join(checks)}, "field type mismatch");')
            if "[meo_arg_i]" in field:
                require(op == "address", "iteration requires fixed storage")
                return field
            slot = f"meo_arg_{len(self.checks)}"
            self.checks.append(f"{target} {slot} = {field};")
            if op == "field" and target.endswith("*"):
                self.guard("!" + slot)
            return slot
        raise ValueError(f"unsupported projection {op!r}")
