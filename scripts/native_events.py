"""Offline generation of a reviewed event registration and integer ticket bridge."""
from pathlib import Path
import re

from native_contracts import fields, require
from native_resources import identifier
from native_types import IDENT


def plain(t, base, depth=0):
    return (t.get("base") == base and t["pointer_depth"] == depth and not t["qualifiers"]
            and not t["array_bounds"] and "unresolved" not in t)


def prototype(fn):
    return (fn.get("prototype") and not fn.get("variadic") and fn.get("convention") == "cdecl"
            and not fn.get("attributes") and not fn.get("parameter_attributes"))


def callback(t, count):
    fn = t.get("function", {})
    require(t["pointer_depth"] == 1 and not t["qualifiers"] and not t["array_bounds"]
            and prototype(fn) and plain(fn["result"], "void") and len(fn["parameters"]) == count
            and plain(fn["parameters"][0], "void", 1),
            "expected a fixed void callback with native context first")
    return fn["parameters"]


def record_pointer(t, const=False):
    tag = t.get("tag", "")
    require(tag.startswith("struct ") and IDENT.fullmatch(tag[7:]) and t["pointer_depth"] == 1
            and not t["array_bounds"] and t["qualifiers"] == (
                [dict(depth=1, qualifiers="const")] if const else []),
            "expected a named struct pointer with matching constness")
    return tag


def review(surface, contracts, symbol, spec):
    fields(spec, ("name", "handler", "stop", "validate", "identity", "fields", "thread", "posts",
                  "delivery", "capacity", "coalesce", "overflow", "failure", "release"))
    require(identifier(spec["name"]) and identifier(spec["handler"]), "invalid event or handler name")
    require(spec["thread"] == "main" and spec["posts"] == "any" and spec["delivery"] == "queued",
            "expected queued notifications with entry-thread ownership and any-thread posts")
    require(type(spec["capacity"]) is int and spec["capacity"] == 4 and
            spec["coalesce"] == "none" and spec["overflow"] == "reject-new",
            "expected four FIFO slots, no coalescing and reject-new overflow")
    require(spec["failure"] == "null-quiescent" and spec["release"] == "stop-then-ack",
            "expected quiescent failure and stop-then-ack release")
    names = [symbol, spec["stop"], spec["validate"]]
    require(all(isinstance(n, str) and IDENT.fullmatch(n) for n in names) and len(set(names)) == 3,
            "expected distinct registration, stop and validation names")
    for n in names:
        item = surface["api"].get(n, {})
        require(item.get("kind") == "FunctionDecl" and prototype(item) and n not in surface["macros"],
                f"{n}: expected an ordinary fixed C prototype")
        require(n == symbol or contracts.get(n, {}).get("event_for") == symbol,
                f"{n}: missing event_for decision for {symbol}")
    start, stop, check = (surface["api"][n] for n in names)
    handle = record_pointer(start["result"])
    args = start["parameters"]
    require(len(args) == 2 and plain(args[1], "void", 1), "expected callback and native context")
    event = record_pointer(callback(args[0], 2)[1], const=True)
    args = stop["parameters"]
    require(plain(stop["result"], "void") and len(args) == 3 and record_pointer(args[0]) == handle
            and plain(args[2], "void", 1), "expected void stop(handle, done, context)")
    callback(args[1], 1)
    keys, payload = spec["identity"], spec["fields"]
    require(isinstance(keys, list) and len(keys) >= 2 and isinstance(payload, list) and payload,
            "expected object identity including generation and at least one payload field")
    selected = keys + payload
    require(all(isinstance(n, str) and IDENT.fullmatch(n) for n in selected)
            and len(set(selected)) == len(selected), "expected distinct event fields")
    args = check["parameters"]
    require(plain(check["result"], "int") and len(args) == 1 + len(keys)
            and record_pointer(args[0]) == handle and all(plain(t, "int") for t in args[1:]),
            "expected C int validation of subscription and object identity")
    members = surface["api"].get(event, {}).get("fields", [])
    for name in selected:
        matches = [m for m in members if m.get("name") == name]
        require(len(matches) == 1 and "width_bits" not in matches[0]
                and plain(matches[0].get("type", {}), "int"), f"{event}.{name}: expected a plain C int field")
    return handle, event, selected


def adapter(surface, contracts, symbol):
    spec = contracts[symbol]["events"]
    handle, event, selected = review(surface, contracts, symbol, spec)
    name = spec["name"]
    prefix = "meo_events_" + symbol + "_"
    indices = range(len(selected))
    outputs = ", ".join(f"int *out{i}" for i in indices)
    replacements = dict(PROVIDER_TYPE=handle, EVENT_TYPE=event, SUBSCRIBE=symbol,
                        UNSUBSCRIBE=spec["stop"], VALIDATE=spec["validate"],
                        FIELD_COUNT=str(len(selected)), FIELD_OUTPUTS=outputs,
                        COPY_FIELDS=", ".join("notice->" + field for field in selected),
                        IDENTITY_FIELDS=", ".join(f"copy.values[{i}]" for i in range(len(spec["identity"]))),
                        WRITE_OUTPUTS="\n    ".join(f"*out{i} = copy.values[{i}];" for i in indices))
    template = Path(__file__).with_name("native_events.c.in").read_text(encoding="utf8")
    unit = re.sub(r"\b[A-Z_]+\b", lambda m: replacements.get(m[0], m[0]), template.replace("ev_", prefix))
    out = ", ".join(f"c_inout c_int v_field{i}" for i in indices)
    signatures = [
        ("start", "void *", "int (*)(void *, int64_t), void *, void (*)(void *)", "NativePtr",
         "c_callback_int64 v_post, NativePtr v_context, c_callback_done v_done"),
        ("stop", "void", "void *", "void", "NativePtr v_handle"),
        ("pending", "int", "void", "c_int", ""),
        ("overflow", "int", "void", "c_int", ""),
        ("take", "int64_t", "int64_t, " + outputs, "int64", "int64 v_ticket, " + out),
        ("cancel", "int", "int64_t", "c_int", "int64 v_turn"),
        ("finish", "void", "int64_t", "void", "int64 v_turn")]
    prototypes, declarations, exports = [], [], {}
    for suffix, ctype, params, result, args in signatures:
        local, external = name + suffix.capitalize(), prefix + suffix
        exports[local] = external
        prototypes.append(f"{ctype} {external}({params});")
        declarations.append(f'extern "C" {result} {local}({args}) as "{external}";')
    values = ", ".join(f"v_field{i}" for i in indices)
    helper = [f"void {name}Dispatch(int64 v_ticket) {{",
              *(f"    int64 v_field{i} = 0;" for i in indices),
              "    int64 v_turn = 0;",
              f"    unsafe {{ v_turn = {name}Take(v_ticket, {values}); }}",
              "    if (v_turn == 0) { return; }",
              f"    try {{ {spec['handler']}(v_turn, {values}); }}",
              f"    finally {{ unsafe {{ {name}Finish(v_turn); }} }}", "}"]
    return dict(outcome="generated adapter", local=name + "Start", external=prefix + "start",
                exports=exports, tags=[], declaration=declarations[0], additional=declarations[1:],
                prototype=prototypes[0], headers=prototypes[1:], helper=helper, unit=unit.splitlines())
