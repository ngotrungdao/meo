"""Validate author promises for the configured C API. No pointer defaults."""
from native_discovery import where
from native_types import IDENT, SCALAR


# A uint32_t in a C header gives no evidence that it represents Unicode.
# The author must explicitly request char4 validation for that position.
REPLY_ABI = {meo: c for c, meo in SCALAR.items() if not meo.startswith("c_")}
REPLY_ABI["char4"] = "uint32_t"


def require(test, message):
    if not test:
        raise ValueError(message)


def fields(obj, required, optional=()):
    require(isinstance(obj, dict), "expected a JSON object")
    missing = set(required) - obj.keys()
    extra = obj.keys() - set(required) - set(optional)
    require(not missing, f"missing fields {sorted(missing)}")
    require(not extra, f"unknown or conflicting fields {sorted(extra)}")


def choice(value, field, allowed):
    require(value in allowed, f"{field} must be one of {', '.join(allowed)}")


def explanation(value):
    require(isinstance(value, str) and value.strip() and
            value.strip().lower() not in ("unknown", "todo", "?", "unspecified"),
            "a specific reason is required")


def snapshot_types(slot, text_records=()):
    if slot.startswith("copy List<") and slot[-1:] == ">":
        t = slot[10:-1]
        if t.startswith("embed List<") and t.endswith(">"):
            require(t[11:-1] in REPLY_ABI, "expected embedded scalar rows")
            return [t[11:-1], "uint64"]
        require(t in REPLY_ABI or t == "string" or t in text_records or (t.startswith("weak ") and IDENT.fullmatch(t[5:])) or
                (t.startswith("struct ") and IDENT.fullmatch(t[7:])), "invalid list snapshot element")
        return [t]
    if slot.startswith("copy Set<") and slot[-1:] == ">":
        items = [slot[9:-1]]
    elif slot.startswith("copy Map<") and slot[-1:] == ">":
        items = slot[9:-1].split(", ")
        require(len(items) == 2, "expected map key and value")
    else:
        return []
    require(all(t in REPLY_ABI for t in items) and items[0] not in ("float32", "float64"),
            "invalid scalar snapshot key or value")
    return items


def ordered_reply(spec):
    """Pin the logical slots independently of the flattened C prototype."""
    fields(spec, ("lifetime", "thread", "reentrant", "stop", "cleanup", "provider",
                  "result", "inputs", "output"), ("text", "snapshots", "handles", "limits", "text_records", "borrow"))
    provider, inputs, result, out = spec["provider"], spec["inputs"], spec["result"], spec["output"]
    require(isinstance(provider, list) and len(provider) <= 30 and
            isinstance(inputs, list) and 1 <= len(inputs) <= 30, "reply arity is outside the approved range")
    slots = [*provider, *inputs, result, out]
    require(all(isinstance(t, str) for t in slots), "expected reply slot names")
    if "borrow bytes" in inputs:
        require(inputs == ["borrow bytes"] and out in REPLY_ABI and
                spec.get("borrow") == dict(access="read", unit="bytes", stable=True, retain=False,
                                           release="after-dispatch"), "invalid borrowed byte contract")
    else:
        require("borrow" not in spec, "unexpected borrow contract")
    handles = [t for t in provider if t.startswith("weak ")]
    rows = spec.get("text_records", {})
    require(isinstance(rows, dict) and (rows or "text_records" not in spec), "expected text record layouts")
    for name, members in rows.items():
        require(isinstance(name, str) and IDENT.fullmatch(name) and name not in REPLY_ABI and
                name != "string" and f"copy List<{name}>" in inputs, "invalid text record name or slot")
        require(isinstance(members, list) and members and
                all(isinstance(f, str) and IDENT.fullmatch(f) and f.startswith("v_") and len(f) > 2
                    for f in members) and len(set(members)) == len(members), "invalid text record fields")
    containers = [t for t in inputs if snapshot_types(t, rows)]
    lists = [t for t in handles if t.startswith("weak List<")]
    for item in lists:
        require(item[-1:] == ">" and ((item.startswith("weak List<weak ") and IDENT.fullmatch(item[15:-1])) or
                (item.startswith("weak List<embed ") and IDENT.fullmatch(item[16:-1]))), "invalid ID list")
    for item in containers:
        if item.startswith("copy List<weak "):
            name = item[15:-1]
            require(f"weak List<weak {name}>" in lists or f"weak List<embed {name}>" in lists,
                    "unbound weak ID list")
    if "limits" in spec:
        fields(spec["limits"], ("bytes", "entries"))
        size, count = spec["limits"]["bytes"], spec["limits"]["entries"]
        require(type(size) is int and 1 <= size <= 16777216 and
                type(count) is int and 1 <= count <= 65536, "invalid reply copy limits")
    else:
        size, count = 1048576, 1024
    require(result in REPLY_ABI and all(t in REPLY_ABI or t in handles for t in provider),
            "reply provider requires scalars or weak IDs and a scalar result")
    require(all(t in REPLY_ABI or (t in handles and t not in lists) or t in containers or t in ("copy string", "borrow bytes") or
                t.startswith("struct ") for t in inputs), "unsupported reply input or unbound weak ID")
    output_items = snapshot_types(out)
    if output_items:
        require("string" not in output_items and "embed " not in out, "expected a flat output collection")
        if out.startswith("copy List<weak "):
            require(output_items[0] in handles, "expected a matching provider ID")
    require(output_items or out in REPLY_ABI or out == "copy string" or out.startswith("struct "),
            "unsupported reply output")
    snapshots = any(t in containers for t in inputs)
    if handles or snapshots:
        require(output_items or out in REPLY_ABI, "snapshots and weak IDs require a scalar answer")
    if rows or "copy string" in slots or "copy List<string>" in slots:
        require(spec.get("text") == dict(encoding="UTF-8", unit="bytes", limit=size,
                input="copy", output="caller-buffer", capacity="argument", retain=False,
                release="after-dispatch"), "reply requires an explicit UTF-8 copy contract")
    else:
        require("text" not in spec, "unexpected text contract")
    if snapshots or output_items:
        direction = ("inout" if snapshots else "output") if output_items else "input"
        require(spec.get("snapshots") == dict(direction=direction, count="per-array", order="insertion",
                limit=count, duplicate="reject", ownership="copy", release="after-dispatch"),
                "reply requires an explicit bounded snapshot contract")
    else:
        require("snapshots" not in spec, "unexpected snapshot contract")
    if handles:
        require(all(t in lists or IDENT.fullmatch(t[5:]) for t in handles) and
                spec.get("handles") == dict(owner="caller", lifetime="call", access="weak-read",
                expired="null", unknown="stop", retain=False, forward=False),
                "reply requires an explicit call-only weak ID contract")
    else:
        require("handles" not in spec, "unexpected handle contract")


def scalar(ctype):
    return not ctype["pointer_depth"] and "base" in ctype and ctype["base"] != "void"


def predicate(test, result, unconditional):
    allowed = [unconditional]
    if result["pointer_depth"]:
        allowed += ["null", "nonnull"]
    elif result.get("base") == "_Bool":
        allowed += ["true", "false"]
    elif "integer_rank" in result:
        allowed += ["zero", "nonzero"]
        if unconditional == "none" and not result["base"].startswith("unsigned"):
            allowed.append("negative")
    choice(test, "error or transfer predicate for " + result["spelling"], allowed)


def c_int(value):
    return type(value) is int and -(2**31) <= value < 2**31


def check_call(call, result):
    fields(call, ("errors", "blocking", "thread"))
    if isinstance(call["errors"], dict):
        fields(call["errors"], ("success",))
        codes = call["errors"]["success"]
        require(scalar(result) and result["base"] == "int" and isinstance(codes, list)
                and codes and all(map(c_int, codes)) and len(codes) == len(set(codes)),
                "success list requires distinct C int result codes")
    else:
        predicate(call["errors"], result, "none")
    choice(call["blocking"], "blocking", ("never", "may-block"))
    choice(call["thread"], "thread", ("any", "owner", "main"))


def parent_index(spec, params):
    index = spec.get("parent")
    require(type(index) is int and 0 <= index < len(params) and
            params[index]["kind"] == "borrow" and not params[index].get("nullable"),
            "parent must name a non-null borrowed handle parameter")


def validate_buffer(spec, ctype, params, types):
    fields(spec, ("kind", "direction", "nullable", "units", "capacity", "retention",
                  "storage", "owner", "release"), ("parent",))
    choice(spec["units"], "units", ("bytes", "elements", "utf8"))
    choice(spec["retention"], "retention", ("borrow", "copy", "retain"))
    capacity = spec["capacity"]
    require(spec["units"] != "elements" or ctype.get("base") != "void",
            "void buffers require byte counts")
    if spec["units"] == "utf8":
        require(capacity == "nul" and ctype.get("base") == "char", "utf8 requires NUL-terminated char data")
    elif isinstance(capacity, dict):
        fields(capacity, ("parameter",))
        index = capacity["parameter"]
        require(type(index) is int and 0 <= index < len(types) and
                params[index]["kind"] == "value" and scalar(types[index]) and
                "integer_rank" in types[index] and types[index]["base"] != "_Bool",
                "capacity must name an integer value parameter")
    else:
        require(type(capacity) is int and capacity > 0, "capacity requires a positive count or parameter")
    require(spec["owner"] == "caller", "caller must own the supplied storage")
    if spec["retention"] == "retain":
        require(spec["storage"] == "stable" and spec["release"] == "parent-close",
                "retention requires stable storage until parent-close")
        parent_index(spec, params)
        return "Keep caller-owned storage stable until the parent closes and all native access has ended."
    require("parent" not in spec and spec["release"] == "return",
            "call-scoped storage expires at return and cannot have a parent")
    if spec["retention"] == "copy":
        require(spec["direction"] == "in", "copy requires input data")
    if spec["storage"] == "temporary":
        require(spec["retention"] == "copy" and spec["units"] == "utf8" and
                const_pointee(ctype) and not spec["nullable"],
                "a temporary requires a copying, non-null const char * UTF-8 input")
        return "Copy before return. Never retain or free the temporary NUL-terminated UTF-8 buffer."
    require(spec["storage"] == "scoped", "expected scoped storage")
    return "The caller keeps the storage alive through the call. Native access ends before return."


def const_pointee(ctype):
    return any(q["depth"] == ctype["pointer_depth"] and "const" in q["qualifiers"].split()
               for q in ctype["qualifiers"])


def slot(spec, ctype, params, types, result, is_result):
    kind = spec["kind"]
    depth = ctype["pointer_depth"]
    if not depth and kind == "record":
        fields(spec, ("kind",))
        require(ctype.get("tag", "").startswith("struct ") and not ctype["qualifiers"]
                and not ctype["array_bounds"], "expected an unqualified named C struct value")
        return "Copy the complete scalar record by value. No pointer or ownership fields."
    if not depth and kind == "tagged" and is_result:
        fields(spec, ("kind", "tag", "payload", "member", "equals"))
        require(ctype.get("tag", "").startswith("struct ") and c_int(spec["equals"]) and
                all(isinstance(spec[k], str) and IDENT.fullmatch(spec[k]) for k in ("tag", "payload", "member")),
                "expected a tagged record, named fields and a C int tag")
        return "Check the discriminant before copying the active scalar union member."
    if not depth and kind == "constant" and not is_result:
        fields(spec, ("kind", "value"))
        require(ctype.get("base") == "int" and c_int(spec["value"]), "expected a checked C int constant")
        return "Always supply the reviewed C int value."
    if not depth:
        expected = "void" if ctype.get("base") == "void" else "value"
        require(scalar(ctype) or (expected == "void" and is_result),
                "aggregate or unresolved value needs a separate adapter review")
        fields(spec, ("kind",))
        require(kind == expected, "expected " + expected)
        return "No result." if expected == "void" else "Pass by value without retaining storage."

    require("unresolved" not in ctype and not ctype["array_bounds"], "unresolved pointer shape")
    require(type(spec.get("nullable")) is bool, "pointer requires explicit boolean nullable")
    if kind == "omit-output" and not is_result:
        fields(spec, ("kind", "nullable"))
        require(spec["nullable"] and depth == 2 and const_pointee(ctype) and
                ctype.get("base") == "char", "only an optional borrowed const char ** output can be omitted")
        return "Pass NULL. No output address or borrowed pointer escapes."
    if kind == "output" and not is_result:
        fields(spec, ("kind", "nullable", "commit"))
        require(depth == 1 and ctype.get("base") in SCALAR and not ctype["qualifiers"]
                and not spec["nullable"] and scalar(result) and result["base"] == "int",
                "output requires a writable non-null scalar slot and C int status")
        choice(spec["commit"], "output commit", ("zero", "nonzero", "always"))
        return "Stage the typed scalar output. Overwrite caller storage only on the reviewed status."
    if "function" in ctype:
        fields(spec, ("kind", "nullable", "lifetime", "delivery", "thread"), ("parent", "release"))
        callback = ctype["function"]
        require(kind == "callback" and not is_result and depth == 1 and callback["prototype"]
                and not callback["variadic"] and callback["convention"] == "cdecl"
                and callback["result"].get("base") == "void" and not callback["result"]["pointer_depth"],
                "expected a fixed void callback with the ordinary C convention")
        require(spec["delivery"] == "queued", "only queued notifications are supported")
        choice(spec["thread"], "callback thread", ("owner", "main", "foreign"))
        choice(spec["lifetime"], "callback lifetime", ("call", "registered"))
        if spec["lifetime"] == "registered":
            parent_index(spec, params)
            require(spec.get("release") == "unregister-and-drain", "registered callback must unregister-and-drain")
            return "Queue copied data only. Unregister and drain in-flight callbacks before parent cleanup."
        require("parent" not in spec and "release" not in spec, "call callback cannot escape")
        return "Queue copied data only. The callback and context expire before return."

    require(depth == (2 if kind == "owned" and not is_result else 1),
            "unsupported pointer depth for " + kind)
    if kind == "borrow":
        if is_result:
            fields(spec, ("kind", "nullable", "owner", "parent", "expiry"))
            require(spec["owner"] == "parent", "borrowed result requires a parent owner")
            parent_index(spec, params)
            choice(spec["expiry"], "expiry", ("next-call", "parent-close"))
            return "Never free the borrowed result. Expire it at the declared boundary or earlier parent close."
        fields(spec, ("kind", "nullable", "direction", "owner"))
        require(spec["owner"] == "caller", "borrowed input must stay with the caller")
        choice(spec["direction"], "direction", ("in", "inout"))
        require(not const_pointee(ctype) or spec["direction"] == "in", "cannot write a const pointee")
        return "Borrow the caller's handle for the call only. Do not retain or release it."
    if kind == "buffer" and not is_result:
        choice(spec.get("direction"), "direction", ("in", "out", "inout"))
        require(not const_pointee(ctype) or spec["direction"] == "in", "cannot write a const pointee")
        return validate_buffer(spec, ctype, params, types)
    if kind == "release" and not is_result:
        fields(spec, ("kind", "nullable"))
        require(not spec["nullable"], "release requires a live non-null handle")
        return "Consume the current generation exactly once, including on a release error."
    if kind in ("owned", "take"):
        fields(spec, ("kind", "nullable", "release", "transfer"), ("parent",) if kind == "owned" else ())
        require(isinstance(spec["release"], str) and IDENT.fullmatch(spec["release"]),
                "name a reviewed release function")
        if "parent" in spec:
            parent_index(spec, params)
        if kind == "take":
            require(not is_result and not spec["nullable"], "take requires an owned input")
            predicate(spec["transfer"], result, "always")
            return "Transfer only on the stated raw result. Otherwise the original owner must release."
        if is_result:
            require(spec["transfer"] == "nonnull", "owned result must transfer on nonnull")
        else:
            require(not any(q["depth"] == 1 and "const" in q["qualifiers"].split()
                            for q in ctype["qualifiers"]), "owned output slot cannot be const")
            predicate(spec["transfer"], result, "always")
        return "Register each eligible non-null handle before error translation. Release once before any parent."
    raise ValueError(f"unsupported pointer contract {kind!r} for {ctype['spelling']}")


def resolve(spec, rules, used):
    require(isinstance(spec, dict), "expected an explicit decision")
    if "use" not in spec:
        return spec, {}
    fields(spec, ("use",), ("override", "reason"))
    name = spec["use"]
    require(isinstance(name, str) and name in rules, f"unknown rule {name!r}")
    used.add(name)
    values = rules[name]
    source = dict(rule=name)
    if "override" in spec:
        change = spec["override"]
        require(isinstance(change, dict) and change, "empty rule override")
        explanation(spec.get("reason"))
        source.update(overridden=sorted(change), reason=spec["reason"])
        values = {**values, **change}
    else:
        require("reason" not in spec, "reason without override")
    return values, source


def fixed_variadic(api, profile):
    """A reviewed literal and an exact promoted argument list, never C source."""
    fields(profile, ("format", "arguments"))
    fmt, args = profile["format"], profile["arguments"]
    require(api.get("variadic") and len(api["parameters"]) == 1 and
            api["result"].get("base") == "int" and scalar(api["result"]),
            "expected C int (const char *, ...) for a fixed format")
    p = api["parameters"][0]
    require(p.get("base") == "char" and p["pointer_depth"] == 1 and const_pointee(p)
            and len(p["qualifiers"]) == 1 and p["qualifiers"][0]["qualifiers"] == "const",
            "expected a single const char * format")
    formats = {"int": "%d", "short": "%d", "signed char": "%d", "unsigned int": "%u",
               "float": "%.1f", "double": "%.1f"}
    require(isinstance(args, list) and 1 <= len(args) <= 16 and
            all(isinstance(t, str) and t in formats for t in args) and
            fmt == " ".join(formats[t] for t in args), "format and promoted arguments disagree")
    return [dict(spelling=t, base=t, pointer_depth=0, array_bounds=[], qualifiers=[], typedefs=[])
            for t in args]


def reviewed_function(api, decision, rules, used):
    fields(decision, ("call", "result", "parameters"),
           ("name", "macro", "owner", "byte_adapter", "accessors", "variadic"))
    require(api.get("prototype") and api["convention"] == "cdecl"
            and bool(api.get("variadic")) == ("variadic" in decision),
            "expected a fixed C prototype")
    types, result = api["parameters"], api["result"]
    if "variadic" in decision:
        types = fixed_variadic(api, decision["variadic"])
        require(isinstance(decision["parameters"], list)
                and all(p == {"kind": "value"} for p in decision["parameters"])
                and decision["result"] == {"kind": "value"},
                "fixed variadic calls require explicit scalar values")
    require(isinstance(decision["parameters"], list) and len(decision["parameters"]) == len(types),
            f"expected {len(types)} ordered parameter decisions")
    call, source = resolve(decision["call"], rules, used)
    check_call(call, result)
    expanded = dict(call=dict(decision=call, **source), parameters=[])
    if "accessors" in decision or "variadic" in decision:
        require(not {"macro", "owner", "byte_adapter"}.intersection(decision) and
                not ("accessors" in decision and "variadic" in decision), "conflicting adapter settings")
    for key in ("owner", "byte_adapter", "accessors", "variadic"):
        if key in decision:
            require("macro" not in decision, "macros cannot manage resources")
            expanded[key] = decision[key]
    if "name" in decision:
        name = decision["name"]
        require(isinstance(name, str) and IDENT.fullmatch(name) and name[0].isalpha(),
                "expected a Meo binding name")
        expanded["name"] = name
    slots = []
    for index, item in enumerate([decision["result"], *decision["parameters"]]):
        label = f"parameter {index-1}" if index else "result"
        try:
            spec, provenance = resolve(item, rules, used)
            require(isinstance(spec.get("kind"), str), "missing explicit kind")
            slots.append(dict(decision=spec, **provenance))
        except ValueError as error:
            raise ValueError(f"{label}: {error}") from error
    params = [item["decision"] for item in slots[1:]]
    for index, (item, ctype) in enumerate(zip(slots, [result, *types])):
        item["type"] = ctype["spelling"]
        if index:
            item["name"] = ctype.get("name")
        try:
            item["promise"] = slot(item["decision"], ctype, params, types, result, index == 0)
        except ValueError as error:
            label = f"parameter {index-1}" if index else "result"
            raise ValueError(f"{label} ({ctype['spelling']}): {error}") from error
    if call["errors"] == "null":
        require(slots[0]["decision"]["nullable"], "null error requires a nullable result")
    if any(p["kind"] == "release" for p in params):
        require(len(params) == 1 and not result["pointer_depth"] and
                (result.get("base"), call["errors"]) in (("int", "nonzero"), ("void", "none")),
                "release must take one pointer and return void or C int with nonzero error")
    expanded.update(result=slots[0], parameters=slots[1:])
    return expanded


def check_releases(name, entry, contracts, api):
    info = api[name]
    for index, (item, ctype) in enumerate(zip([entry["result"], *entry["parameters"]],
                                              [info["result"], *info["parameters"]])):
        decision = item["decision"]
        if decision["kind"] not in ("owned", "take"):
            continue
        release = decision["release"]
        binding = contracts.get(release, {})
        arguments = binding.get("parameters", [])
        label = f"parameter {index-1}" if index else "result"
        require(len(arguments) == 1 and arguments[0]["decision"]["kind"] == "release",
                f"{label}: {release} must be a reviewed release in this selection")
        affinity = binding["call"]["decision"]["thread"]
        require(affinity in ("any", entry["call"]["decision"]["thread"]),
                f"{label}: {release} has an incompatible thread restriction")
        target = api[release]["parameters"][0]
        require(ctype.get("base") == target.get("base") and ctype.get("tag") == target.get("tag")
                and const_pointee(ctype) == const_pointee(target),
                f"{label}: {release} does not match the owned pointee and constness")


def final_declarations(constants):
    lines = []
    for name in sorted(constants):
        item = constants[name]
        require(item["width"] in (8, 16, 32, 64), "unsupported constant width")
        prefix = "int" if item["signed"] else "uint"
        lines.append(f'public final {prefix}{item["width"]} v_{name} = {item["value"]};')
    return "\n".join(lines) + "\n"


def draft_decisions(report):
    """Draft with existing review fields. Never infer a pointer or call policy."""
    functions = {}
    for name in sorted(selection(report)):
        item = report["discovery"]["api"].get(name, {})
        if (item.get("kind") != "FunctionDecl" or not item.get("prototype") or
                item.get("variadic") or item.get("convention") != "cdecl"):
            functions[name] = {}
            continue
        result = item["result"]
        kind = "void" if not result["pointer_depth"] and result.get("base") == "void" else (
            "value" if scalar(result) else "?")
        functions[name] = dict(call=dict(errors="?", blocking="?", thread="?"),
                               result=dict(kind=kind),
                               parameters=[dict(kind="value" if scalar(t) else "?")
                                           for t in item["parameters"]])
    return dict(schema=1, inspection=report["inspection"], rules={}, functions=functions)


def selection(report):
    return set(report["discovery"]["requested"] or report["declarations"])


def macro_prototype(macro, decision):
    """The author supplies the scalar ABI. The generated unit verifies it with Clang."""
    require(macro and macro["classification"] == "adapter", "expected a public function-like macro")
    signature = decision["macro"]
    fields(signature, ("result", "parameters"))
    params = signature["parameters"]
    head, separator, _ = macro["definition"].partition(")")
    names = [name.strip() for name in head[1:].split(",")] if head[1:].strip() else []
    require(separator and all(IDENT.fullmatch(n) for n in names) and
            signature["result"] == "int" and params == ["int"] * len(names),
            "expected fixed-arity int macro with matching parameter count")
    integer = dict(spelling="int", base="int", integer_rank="int", pointer_depth=0,
                   qualifiers=[], array_bounds=[], typedefs=[])
    return dict(kind="FunctionDecl", prototype=True, convention="cdecl", result=integer,
                spelling="int (" + (", ".join(params) or "void") + ")",
                parameters=[dict(integer, name=n) for n in names])


def expand(report, decisions):
    fields(decisions, ("schema", "inspection", "rules", "functions"))
    require(type(decisions["schema"]) is int and decisions["schema"] == 1, "expected review schema 1")
    require(decisions["inspection"] == report["inspection"],
            "decisions refer to a different inspection, review changes before updating")
    rules, functions = decisions["rules"], decisions["functions"]
    require(isinstance(rules, dict) and isinstance(functions, dict), "expected rules and functions objects")
    for name, value in rules.items():
        require(IDENT.fullmatch(name) and isinstance(value, dict) and value and
                not {"use", "override", "reason"}.intersection(value),
                f"{name}: expected a named, non-recursive decision rule")
    selected = selection(report)
    require(selected, "no selected functions, inspect with --symbols")
    require(not functions.keys() - selected, f"unrequested decisions {sorted(functions.keys() - selected)}")
    surface = report["discovery"]
    api, contracts, used = surface["api"], {}, set()
    for name in sorted(selected):
        item = api.get(name, {})
        location = surface["requested"].get(name, {}).get("location")
        if not location and item.get("sites"):
            location = item["sites"][0]["location"]
        origin = where(location) if location else surface["entry"]
        try:
            decision = functions.get(name)
            require(isinstance(decision, dict), "missing explicit function decision or exclusion")
            if "exclude" in decision or "manual" in decision:
                key = "manual" if "manual" in decision else "exclude"
                fields(decision, (key,))
                explanation(decision[key])
                entry = {key: decision[key]}
            elif "reply" in decision:
                fields(decision, ("reply",))
                reply = decision["reply"]
                require(isinstance(reply, dict), "expected a reply object")
                if "inputs" in reply:
                    ordered_reply(reply)
                else:
                    types = ("input", "output") if "input" in reply or "output" in reply else ()
                    fields(reply, ("lifetime", "thread", "reentrant", "stop", "cleanup", *types))
                    for key in types:
                        require(isinstance(reply[key], str) and reply[key] in REPLY_ABI,
                                f"reply {key} must be a supported non-null scalar")
                require(reply["lifetime"] == "call" and reply["thread"] == "caller" and
                        reply["reentrant"] is False and reply["cleanup"] == "before-return",
                        "reply requires caller-thread, non-reentrant execution and cleanup before return")
                require(type(reply["stop"]) is int and reply["stop"] == 1,
                        "reply requires integer stop status 1")
                require(item.get("kind") == "FunctionDecl", "reply requires a C function")
                entry = dict(reply=reply, signature=item["spelling"])
            elif "worker" in decision or "worker_for" in decision:
                key = "worker" if "worker" in decision else "worker_for"
                fields(decision, (key,))
                entry = {key: decision[key], "signature": item.get("spelling")}
            elif "events" in decision or "event_for" in decision:
                key = "events" if "events" in decision else "event_for"
                fields(decision, (key,))
                entry = {key: decision[key], "signature": item.get("spelling")}
            else:
                if "macro" in decision:
                    item = macro_prototype(surface["macros"].get(name), decision)
                require(item.get("kind") == "FunctionDecl", surface["requested"].get(name, {}).get(
                    "reason", "not an active public function"))
                entry = reviewed_function(item, decision, rules, used)
                entry.update(signature=item["spelling"], scalar_candidate=name in report["declarations"])
                if "macro" in decision:
                    entry["macro"] = decision["macro"]
            contracts[name] = dict(source=origin, **entry)
        except ValueError as error:
            raise ValueError(f"{origin}: {name}: {error}") from error
    for name, entry in contracts.items():
        if "parameters" in entry and "macro" not in entry:
            try:
                check_releases(name, entry, contracts, api)
            except ValueError as error:
                raise ValueError(f"{entry['source']}: {name}: {error}") from error
    require(not rules.keys() - used, f"unused decision rules {sorted(rules.keys() - used)}")
    return contracts
