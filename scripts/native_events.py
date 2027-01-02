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


# Version 2 is an offline author decision. The runtime receives only an
# int64 ticket, including when the native snapshot holds a counted string.
SCALARS = {"int", "unsigned int", "short", "unsigned short", "signed char",
           "unsigned char", "_Bool", "long long"}


def layout(spec, event, members):
    keys, payload = spec["identity"], spec["fields"]
    version = spec.get("version", 1)
    require(type(version) is int and version in (1, 2, 3), "unsupported event version")
    if version == 3:
        count = spec.get("registrations")
        require(type(count) is int and 2 <= count <= 1024,
                "event version 3 requires registrations from 2 through 1024")
    else:
        require("registrations" not in spec, "registrations require event version 3")
    capacity, merge = spec["capacity"], spec["coalesce"]
    if version == 1:
        require("byte_budget" not in spec and type(capacity) is int and capacity == 4 and
                merge == "none" and spec["overflow"] == "reject-new",
                "expected four FIFO slots, no coalescing and reject-new overflow")
    else:
        require(type(capacity) is int and 1 <= capacity <= 1024, "expected capacity 1 through 1024")
        require(spec["overflow"] == "reject-new", "expected reject-new overflow")
        require(len(keys) + len(payload) <= 32, "too many event fields (maximum 32)")

    names = set()

    def member(name):
        require(isinstance(name, str) and IDENT.fullmatch(name) and name not in names,
                "expected distinct event fields")
        names.add(name)
        entries = [m for m in members if m.get("name") == name]
        require(len(entries) == 1 and "width_bits" not in entries[0],
                f"{event}.{name}: missing or bitfield member")
        return entries[0]["type"]

    content = None
    values = []
    for index, item in enumerate(keys + payload):
        name = item.get("name") if isinstance(item, dict) else item
        t = member(name)
        if isinstance(item, str):
            require(plain(t, "int"), f"{event}.{name}: expected a plain C int field")
        else:
            require(version >= 2 and isinstance(item, dict), "typed fields require version 2 or later")
            kind = item.get("type")
            if kind in ("bytes", "utf8"):
                fields(item, ("name", "type", "length", "max_bytes"))
                require(index == len(keys) + len(payload) - 1, "expected one final counted payload")
                limit = item["max_bytes"]
                require(type(limit) is int and 1 <= limit <= 4096, "expected max_bytes 1 through 4096")
                base = "char" if kind == "utf8" else "unsigned char"
                require(t.get("base") == base and t["pointer_depth"] == 1 and not t["array_bounds"]
                        and "unresolved" not in t and t["qualifiers"] == [dict(depth=1, qualifiers="const")],
                        f"{event}.{name}: expected const {base} *")
                content = item
                name = item["length"]
                require(plain(member(name), "int"), "expected a distinct C int length")
            else:
                fields(item, ("name", "type"))
                require(isinstance(kind, str) and kind in SCALARS and plain(t, kind),
                        f"{event}.{name}: unsupported or mismatched scalar layout")
        values.append(name)

    if version == 1:
        return values, None, 0
    if merge != "none":
        fields(merge, ("field", "equals", "replaceable"))
        require(merge["replaceable"] is True and isinstance(merge["field"], str)
                and merge["field"] in payload and type(merge["equals"]) is int
                and -(2**31) <= merge["equals"] < 2**31,
                "expected replaceable state identified by a plain C int payload field")

    # All sizes are bounded before arithmetic. Verify the target layout in C.
    budget = spec.get("byte_budget")
    require(type(budget) is int and 1 <= budget <= 1048576, "expected byte_budget 1 through 1048576")
    # Each snapshot is 8-aligned. Each slot adds a ticket and a padded
    # atomic selector. The owner includes an independent active snapshot.
    byte_count = content["max_bytes"] if content else 0
    snapshot = 8 * (len(values) + (byte_count + 7) // 8)
    slot = 16 + snapshot * (1 if merge == "none" else 2)
    charge = 80 + snapshot + slot * capacity
    if version == 3:
        charge += 16  # session, ticket sequence and padded claim flag
        required = count * (24 + charge)  # registry record plus its channel
        require(required <= budget, f"event registry requires {required} bytes, exceeds byte_budget {budget}")
    else:
        require(charge <= budget, f"event channel requires {charge} bytes, exceeds byte_budget {budget}")
    return values, content, charge


def review(surface, contracts, symbol, spec):
    fields(spec, ("name", "handler", "stop", "validate", "identity", "fields", "thread", "posts",
                  "delivery", "capacity", "coalesce", "overflow", "failure", "release"), ("version", "byte_budget", "registrations"))
    require(identifier(spec["name"]) and identifier(spec["handler"]), "invalid event or handler name")
    require(spec["thread"] == "main" and spec["posts"] == "any" and spec["delivery"] == "queued",
            "expected queued notifications with entry-thread ownership and any-thread posts")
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
    require(isinstance(keys, list) and len(keys) >= 2 and all(isinstance(k, str) for k in keys)
            and isinstance(payload, list) and payload,
            "expected object identity including generation and at least one payload field")
    args = check["parameters"]
    require(plain(check["result"], "int") and len(args) == 1 + len(keys)
            and record_pointer(args[0]) == handle and all(plain(t, "int") for t in args[1:]),
            "expected C int validation of subscription and object identity")
    members = surface["api"].get(event, {}).get("fields", [])
    return handle, event, layout(spec, event, members)


def fragments(filename, first):
    """Share queue and owner logic across the reviewed event profiles."""
    text = Path(__file__).with_name(filename).read_text(encoding="utf8")
    parts = re.split(r"/\* @fragment ([A-Z_]+) \*/\n", text)
    return {first: parts[0], **dict(zip(parts[1::2], parts[2::2]))}


def queue_template(prefix, spec, values, content, charge, replacements):
    template = fragments("native_events.c.in", "body")
    fields = session = ""
    owner = fragments("native_event_owner.c.in", "OWNER_DROP")
    if not charge:
        fifo = fragments("native_event_fifo.c.in", "queue")["queue"]
        replacements.update(RESERVE=f"atomic_exchange(&{prefix}reserved, 1)",
                            QUEUE_INIT=f"""        atomic_init(&ch->prepared, 0);
        atomic_init(&ch->published, 0);
        atomic_init(&ch->consumed, 0);
        ch->subscription = ++{prefix}serial;""")
    else:
        pieces = fragments("native_event_queue.c.in", "queue")
        if spec["version"] == 3:
            registry = fragments("native_event_registry.c.in", "STATE")
            for key, section in registry.items():
                if key in owner:
                    owner[key] = section
                elif key in template:
                    template[key] = section
                else:
                    pieces[key] = section
            fields = "    uint32_t session, sequence;\n    int claimed;\n"
            session = "        ch->session = record->issued;\n"
            replacements.update(REGISTRATIONS=str(spec["registrations"]),
                                TICKET_EXHAUSTED="ch->sequence == UINT32_MAX",
                                NEXT_TICKET="((int64_t)ch->session << 32) | ++ch->sequence")
        else:
            replacements.update(TICKET_EXHAUSTED=prefix + "last_ticket == INT64_MAX",
                                NEXT_TICKET="++" + prefix + "last_ticket")
        fifo = "".join(pieces.pop(k) for k in ("queue", "STATE", "POST", "ROUTING", "TAKE",
                                              "SERIAL_LIMIT", "VALIDATION", "TURN", "RETURN"))
        fifo = fifo.replace("OWNER_FIELDS\n", fields)
        merge = spec["coalesce"]
        replacements.update(
            CAPACITY=str(spec["capacity"]), CHANNEL_BYTES=str(charge), BYTE_BUDGET=str(spec["byte_budget"]),
            COPY_COUNT="1" if merge == "none" else "2", RESERVE=prefix + "busy()",
            QUEUE_INIT=f"""        atomic_init(&ch->count, 0);
        atomic_init(&ch->ready, 0);
        for (unsigned i = 0; i < {spec["capacity"]}; ++i) atomic_init(&ch->slots[i].selected, 0);""",
            PAYLOAD_STORAGE="", COPY_PAYLOAD="", BAD_PAYLOAD="0", MERGED="0",
            COPY_VALUES="\n    ".join(f"dst->values[{i}] = notice->{n};" for i, n in enumerate(values)))
        if content:
            size = content["max_bytes"]
            data, length = "notice->" + content["name"], "notice->" + content["length"]
            bad = f"{length} < 0 || {length} > {size} || ({length} && !{data})"
            if content["type"] == "utf8":
                bad += f" || !{prefix}utf8((const unsigned char *){data}, {length})"
            else:
                pieces["PAYLOAD_CHECK"] = ""
            replacements.update(PAYLOAD_STORAGE=f"unsigned char bytes[{size}];",
                                LENGTH_INDEX=str(len(values) - 1), BAD_PAYLOAD=bad,
                                COPY_PAYLOAD=f"if ({length}) memcpy(dst->bytes, {data}, (size_t){length});")
        else:
            pieces["PAYLOAD_CHECK"] = pieces["BYTE_ACCESS"] = ""
        if merge != "none":
            compare = spec["identity"] + [merge["field"]]
            replacements.update(MERGED=prefix + "merge(ch, notice)", STATE_FIELD=merge["field"],
                                STATE_VALUE=str(merge["equals"]),
                                STATE_DIFFERS=" || ".join(
                                    f"prior->values[{values.index(n)}] != notice->{n}" for n in compare))
        else:
            pieces["MERGE_FUNCTION"] = ""
        for key, source in pieces.items():
            fifo = fifo.replace(key, source.rstrip())
    start = "".join(owner[k] for k in ("OWNER_START", "INITIALIZE", "PUBLISH", "REVOKE", "STOP"))
    fifo = fifo.replace("OWNER_DROP\n", owner["OWNER_DROP"])
    fifo = fifo.replace("OWNER_START\n", start.replace("SET_SESSION\n", session))
    return template["body"].replace("QUEUE_BODY\n", fifo) + template["CONTROL"]


def adapter(surface, contracts, symbol):
    spec = contracts[symbol]["events"]
    handle, event, (selected, content, charge) = review(surface, contracts, symbol, spec)
    name = spec["name"]
    prefix = "meo_events_" + symbol + "_"
    indices = range(len(selected))
    scalar, local_scalar = ("int64_t", "int64") if charge else ("int", "c_int")
    source = "ch->active" if charge else "copy"
    outputs = ", ".join(f"{scalar} *out{i}" for i in indices)
    replacements = dict(PROVIDER_TYPE=handle, EVENT_TYPE=event, SUBSCRIBE=symbol,
                        UNSUBSCRIBE=spec["stop"], VALIDATE=spec["validate"],
                        FIELD_COUNT=str(len(selected)), FIELD_OUTPUTS=outputs,
                        COPY_FIELDS=", ".join("notice->" + field for field in selected),
                        IDENTITY_FIELDS=", ".join(f"{source}.values[{i}]" for i in range(len(spec["identity"]))),
                        WRITE_OUTPUTS="\n    ".join(f"*out{i} = {source}.values[{i}];" for i in indices))
    template = queue_template(prefix, spec, selected, content, charge, replacements)
    unit = re.sub(r"\b[A-Z_]+\b", lambda m: replacements.get(m[0], m[0]), template.replace("ev_", prefix))
    out = ", ".join(f"c_inout {local_scalar} fieldValue{i}" for i in indices)
    multi = spec.get("version") == 3
    key, param = ("int64_t", "int64 sessionValue") if multi else ("void", "")
    c_prefix, arg_prefix = ("int64_t, ", "int64 sessionValue, ") if multi else ("", "")
    if multi:
        outputs = "int64_t *session, " + outputs
        out = "c_inout int64 sessionValue, " + out
    signatures = [
        ("start", "void *", "int (*)(void *, int64_t), void *, void (*)(void *)", "NativePtr",
         "c_callback_int64 postValue, NativePtr contextValue, c_callback_done done"),
        ("stop", "void", "void *", "void", "NativePtr handleValue"),
        ("pending", "int", key, "c_int", param),
        ("overflow", "int", key, "c_int", param),
        ("take", "int64_t", "int64_t, " + outputs, "int64", "int64 ticketValue, " + out),
        ("cancel", "int", c_prefix + "int64_t", "c_int", arg_prefix + "int64 turn"),
        ("finish", "void", c_prefix + "int64_t", "void", arg_prefix + "int64 turn")]
    if multi:
        signatures.append(("claim", "int64_t", "void", "int64", ""))
    if content:
        signatures.append(("byte", "int", c_prefix + "int64_t, int64_t", "c_int",
                           arg_prefix + "int64 turn, int64 indexValue"))
    prototypes, declarations, exports = [], [], {}
    for suffix, ctype, params, result, args in signatures:
        local, external = name + suffix.capitalize(), prefix + suffix
        exports[local] = external
        prototypes.append(f"{ctype} {external}({params});")
        declarations.append(f'extern "C" {result} {local}({args}) as "{external}";')
    values = ", ".join(f"fieldValue{i}" for i in indices)
    session_arg = "sessionValue, " if multi else ""
    helper = [f"void {name}Dispatch(int64 ticketValue) {{",
              *(f"    int64 fieldValue{i} = 0;" for i in indices),
              *(["    int64 sessionValue = 0;"] if multi else []),
              "    int64 turn = 0;",
              f"    unsafe {{ turn = {name}Take(ticketValue, {session_arg}{values}); }}",
              "    if (turn == 0) { return; }",
              f"    try {{ {spec['handler']}({session_arg}turn, {values}); }}",
              f"    finally {{ unsafe {{ {name}Finish({session_arg}turn); }} }}", "}"]
    return dict(outcome="generated adapter", local=name + "Start", external=prefix + "start",
                exports=exports, tags=[], declaration=declarations[0], additional=declarations[1:],
                prototype=prototypes[0], headers=prototypes[1:], helper=helper, unit=unit.splitlines())
