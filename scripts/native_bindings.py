"""Lower reviewed C signatures into private Meo declarations and narrow C wrappers."""
from native_contracts import REPLY_ABI, snapshot_types, const_pointee, fixed_variadic, macro_prototype, require
from native_records import add_accessors, declare, record_name
from native_types import IDENT, SCALAR
from native_resources import byte_adapter, owner_class
from native_events import adapter as event_adapter, prototype, plain
from native_calls import CallPlan
from native_workers import ROLES, adapter as worker_adapter


def reviewed_calls(signatures, required):
    """Plan provider-side projections before inspecting the resulting package API."""
    selected = set(required)
    require(selected and selected <= signatures.keys(),
            f"missing reviewed dependencies {sorted(selected - signatures.keys())}")
    return CallPlan({key: signatures[key] for key in sorted(selected)})


def integer(value):
    return "(-2147483647 - 1)" if value == -(2**31) else str(value)


def pointee(ctype):
    tag = ctype.get("tag", "")
    require(tag.startswith("struct ") and IDENT.fullmatch(tag[7:]),
            "expected a named opaque struct handle")
    require(not const_pointee(ctype) and not ctype["qualifiers"], "qualified handles need a manual adapter")
    return tag, "Bound_" + tag[7:]


def lower_type(ctype, spec, result=False, status=False):
    kind = spec["kind"]
    if kind == "void":
        return "void", "void"
    if kind == "value":
        base = ctype.get("base")
        require(base in SCALAR and not ctype["qualifiers"], "unsupported scalar or qualifier")
        spelling = ctype["spelling"]
        return (spelling, SCALAR[spelling]) if spelling in SCALAR else (base, SCALAR[base])
    if kind == "record":
        return ctype["tag"], record_name(ctype["tag"])
    if kind == "buffer" and spec["storage"] == "scoped":
        base = ctype.get("base")
        readonly = spec["direction"] == "in"
        require(spec["units"] == "elements" and isinstance(spec["capacity"], dict)
                and spec["retention"] == "borrow" and base in SCALAR
                and ctype["qualifiers"] == ([dict(depth=1, qualifiers="const")] if readonly else [])
                and ctype.get("declared", {}).get("array_bounds") in (None, [None]),
                "expected a call-only scalar array and explicit element count")
        return (("const " if readonly else "") + base + " *",
                ("c_in " if readonly else "c_inout ") + SCALAR[base] + "[]" + ("?" if spec["nullable"] else ""))
    if kind == "buffer":
        require(spec["storage"] == "temporary", "requires stable or scoped buffer support")
        return "const char *", "cstring"
    if kind == "output":
        base = ctype["base"]
        return base + " *", "c_inout " + SCALAR[base]
    require(kind in ("owned", "release", "borrow", "take") and not (result and kind == "borrow"),
            f"{kind} requires a manual adapter")
    if kind == "borrow" and spec["direction"] == "in":
        require(ctype["qualifiers"] == [dict(depth=1, qualifiers="const")],
                "read-only handle requires a const pointee")
        tag, name = pointee(dict(ctype, qualifiers=[]))
        return "const " + tag + " *", "c_in " + name + ("?" if spec["nullable"] else "")
    tag, name = pointee(ctype)
    if kind == "owned":
        if result:
            return tag + " *", "c_owned " + name
        suffix = "" if spec["transfer"] == "always" else "_if_" + spec["transfer"]
        return tag + " **", "c_owned_out" + suffix + " " + name
    if kind == "take":
        test = spec["transfer"]
        prefix = "c_take_always" if test == "always" else "c_take_if_" + test
        return tag + " *", prefix + " " + name
    if kind == "release":
        return tag + " *", ("c_release_if_nonzero " if status else "") + "c_inout " + name
    require(spec["direction"] == "inout", "expected a mutable handle")
    return tag + " *", "c_inout " + name + ("?" if spec["nullable"] else "")


def member(record, name):
    matches = [f for f in record["fields"] if f.get("name") == name]
    require(len(matches) == 1 and "type" in matches[0], f"missing typed member {name}")
    return matches[0]["type"]


def record_checks(api, tag):
    rec = api.get(tag, {})
    require("layout" in rec and IDENT.fullmatch(tag.split(" ", 1)[-1]), f"missing layout for {tag}")
    layout = rec["layout"]
    checks = [f'sizeof({tag}) * __CHAR_BIT__ == {layout["size_bits"]}',
              f'__alignof__({tag}) * __CHAR_BIT__ == {layout["alignment_bits"]}']
    for field in rec["fields"]:
        name = field["name"]
        require(name and IDENT.fullmatch(name) and "width_bits" not in field,
                f"unnamed fields and bitfields unsupported in {tag}")
        checks.append(f'__builtin_offsetof({tag}, {name}) * __CHAR_BIT__ == {field["offset_bits"]}')
    return rec, checks


def tagged_result(api, ctype, spec):
    tag = ctype["tag"]
    rec, checks = record_checks(api, tag)
    discriminant = member(rec, spec["tag"])
    payload = member(rec, spec["payload"])
    union = payload.get("tag", "")
    require(union.startswith("union ") and not payload["pointer_depth"] and not payload["array_bounds"],
            "expected a named union field")
    data, offsets = record_checks(api, union)
    for field in (discriminant, member(data, spec["member"])):
        require(field.get("base") == "int" and not field["pointer_depth"] and not field["array_bounds"],
                "tag and member must be C int")
    return checks + offsets


def ordered_slot(surface, records, slot, answer, text_records=()):
    if slot == "borrow bytes":
        return slot, ["const uint8_t *", "uint64_t"]
    if slot == "copy string":
        if answer:
            return slot, ["uint8_t *", "uint64_t", "uint64_t *"]
        return slot, ["const uint8_t *", "uint64_t"]
    if slot.startswith("copy "):
        args = []
        name = slot
        for item in snapshot_types(slot, text_records):
            if item == "string" or item in text_records:
                native = "struct meo_utf8_view"
            else:
                local, types = ordered_slot(surface, records, item, False)
                native = types[0]
                if item.startswith("struct "):
                    name = f"copy List<{local}>"
            args.extend([f"{native} *" if answer else f"const {native} *", "uint64_t"])
        if answer:
            args.append("uint64_t *")
        return name, args
    if slot.startswith("weak List<"):
        return slot, ["const uint64_t *", "uint64_t"]
    if slot.startswith("weak "):
        return slot, ["uint64_t"]
    if slot.startswith("struct "):
        declare(surface["api"], slot, records)
        row = surface["api"][slot]
        require(row["layout"]["size_bits"] <= 65536, "reply record exceeds 8192 bytes")
        return record_name(slot), [slot + (" *" if answer else "")]
    return slot, [REPLY_ABI[slot] + (" *" if answer else "")]


def exact_reply_slot(t, spelling):
    quals = [dict(depth=1, qualifiers="const")] if spelling.startswith("const ") else []
    return (t["spelling"] == spelling and t["qualifiers"] == quals and not t["array_bounds"] and
            "unresolved" not in t and "declared" not in t and "function" not in t and
            t["pointer_depth"] == spelling.count("*"))


def ordered_binding(surface, symbol, api, spec):
    records, seeds, abi, slots, args = {}, [], [], [], ["uint64_t"]
    for i, seed in enumerate(spec["provider"]):
        name, types = ordered_slot(surface, records, seed, False)
        prefix = "w" if seed.startswith("weak ") else "v"
        seeds.append(f"{name} {prefix}_arg{i}")
        abi.extend(types)
    for slot in spec["inputs"]:
        name, types = ordered_slot(surface, records, slot, False, spec.get("text_records", {}))
        slots.append(name)
        args.extend(types)
    out, types = ordered_slot(surface, records, spec["output"], True)
    args.extend(types)
    require(len(abi) <= 30, "reply provider exceeds 32 expanded C parameters")
    require(len(args) <= 32, "reply inputs exceed 32 expanded C parameters")
    bits = 0
    for item in [*spec["inputs"], spec["output"]]:
        if item.startswith("struct "):
            bits += surface["api"][item]["layout"]["size_bits"]
    require(bits <= 163840, "reply record payload exceeds 20480 bytes")
    result = spec["result"]
    co = REPLY_ABI[result]
    params = api.get("parameters", [])
    require(symbol[0].isalpha() and prototype(api) and not api.get("requires_wrapper") and
            exact_reply_slot(api["result"], co) and len(params) == len(abi) + 2 and
            all(exact_reply_slot(t, s) for t, s in zip(params, abi)) and
            exact_reply_slot(params[-1], "uint64_t"), "reply provider prototype mismatch")
    cb = params[-2]
    fn = cb.get("function", {})
    require(cb["pointer_depth"] == 1 and not cb["qualifiers"] and not cb["array_bounds"] and
            "declared" not in cb and "unresolved" not in cb and prototype(fn) and
            exact_reply_slot(fn["result"], "int") and len(fn["parameters"]) == len(args) and
            all(exact_reply_slot(t, s) for t, s in zip(fn["parameters"], args)),
            "reply callback prototype mismatch")
    limits = ""
    if "limits" in spec:
        size, count = spec["limits"]["bytes"], spec["limits"]["entries"]
        limits = f" limits({size}, {count})"
    seeds.append(f"c_reply<({', '.join(slots)}), {out}>{limits} policyValue")
    abi.append(f"int (*)({', '.join(args)})")
    abi.append("uint64_t")
    return dict(outcome="direct binding", local=symbol, external=symbol, unit=[], records=records,
                declaration=f'extern "C" {result} {symbol}({", ".join(seeds)});',
                prototype=f"{co} {symbol}({', '.join(abi)});")


def reply_binding(symbol, api, spec):
    """The compiler supplies the trampoline and ticket. Never guess the ABI."""
    def exact(t, spelling):
        return (t["spelling"] == spelling and not t["qualifiers"] and not t["array_bounds"]
                and "unresolved" not in t and "declared" not in t and "function" not in t
                and t["pointer_depth"] == spelling.count("*"))

    # Old reviews remain pinned to the original int64 signature.
    source, dest = spec.get("input", "int64"), spec.get("output", "int64")
    ci, co = REPLY_ABI[source], REPLY_ABI[dest]
    marker = f"c_reply<{source}, {dest}>" if "input" in spec else "c_reply_int64"
    params = api.get("parameters", [])
    require(symbol[0].isalpha() and prototype(api) and not api.get("requires_wrapper") and
            exact(api["result"], co) and len(params) == 3 and
            exact(params[0], ci) and exact(params[2], "uint64_t"),
            f"reply requires {co} ({ci}, callback, uint64_t)")
    cb = params[1]
    fn = cb.get("function", {})
    require(cb["pointer_depth"] == 1 and not cb["qualifiers"] and not cb["array_bounds"] and
            "declared" not in cb and "unresolved" not in cb and prototype(fn) and
            plain(fn["result"], "int") and fn["result"]["spelling"] == "int" and
            len(fn["parameters"]) == 3 and all(exact(t, s) for t, s in zip(
                fn["parameters"], ("uint64_t", ci, co + " *"))),
            f"reply requires int (*)(uint64_t, {ci}, {co} *)")
    return dict(outcome="direct binding", local=symbol, external=symbol, unit=[],
                declaration=f'extern "C" {dest} {symbol}({source} seedValue, {marker} policyValue);',
                prototype=f"{co} {symbol}({ci}, int (*)(uint64_t, {ci}, {co} *), uint64_t);")


def lower(surface, symbol, entry):
    macro = "macro" in entry
    require(IDENT.fullmatch(symbol), "expected an ordinary C identifier")
    if macro:
        api = macro_prototype(surface["macros"][symbol], entry)
    else:
        api = surface["api"][symbol]
        require(symbol not in surface["macros"], "macro shadows the declaration")
        require(not api.get("attributes") and not api.get("parameter_attributes"),
                "unreviewed ABI attributes")
    if "reply" in entry:
        if "inputs" in entry["reply"]:
            return ordered_binding(surface, symbol, api, entry["reply"])
        return reply_binding(symbol, api, entry["reply"])
    if "byte_adapter" in entry:
        return byte_adapter(symbol, api, entry)
    result = entry["result"]["decision"]
    tagged = result["kind"] == "tagged"
    checks, tags, body, finish, args, params, meo = [], set(), [], [], [], [], []
    records = {}
    if result["kind"] == "record":
        declare(surface["api"], api["result"]["tag"], records)
    if tagged:
        checks = tagged_result(surface["api"], api["result"], result)
        c_result, m_result = "int", "c_int"
    else:
        c_result, m_result = lower_type(api["result"], result, result=True)
        if result["kind"] == "owned":
            tags.add(api["result"]["tag"])
    wrap = macro or api.get("requires_wrapper") or tagged
    types = api["parameters"]
    if "variadic" in entry:
        types = fixed_variadic(api, entry["variadic"])
        args.append('"' + entry["variadic"]["format"] + '"')
        wrap = True
    for i, (ctype, contract) in enumerate(zip(types, entry["parameters"])):
        spec = contract["decision"]
        kind = spec["kind"]
        if kind in ("omit-output", "constant"):
            wrap = True
            args.append("((void *)0)" if kind == "omit-output" else integer(spec["value"]))
            continue
        c_name, m_name = lower_type(ctype, spec, status=c_result != "void")
        if kind == "record":
            declare(surface["api"], ctype["tag"], records)
        elif "tag" in ctype:
            tags.add(ctype["tag"])
        param = f"arg{i}"
        params.append(f"{c_name} {param}")
        meo.append(f"{m_name} arg{i}")
        if kind == "output":
            wrap = True
            body.append(f'{ctype["base"]} slot{i} = 0;')
            args.append(f"&slot{i}")
            condition = {"zero": "rc == 0", "nonzero": "rc != 0", "always": "1"}[spec["commit"]]
            finish.append(f"if ({condition}) *{param} = slot{i};")
        elif "variadic" in entry:
            promoted = {"short": "int", "signed char": "int", "float": "double"}
            args.append(f"({promoted.get(c_name, c_name)}){param}")
        else:
            args.append(param)
    if tagged:
        params.append("int *out")
        meo.append("c_inout c_int memberValue")
    name = entry.get("name", symbol)
    require(name[0].isalpha(), "supply a valid local name")
    external = "meo_wrap_" + symbol if wrap else symbol
    proto = f"{c_result} {external}({', '.join(params) or 'void'})"
    declaration = f'extern "C" {m_result} {name}({", ".join(meo)}) as "{external}";'
    unit = []
    if wrap:
        expr = f"{symbol}({', '.join(args)})"
        if macro:
            checks.append(f"__builtin_types_compatible_p(__typeof__({expr}), int)")
        for check in checks:
            body.append(f'_Static_assert({check}, "{symbol} ABI changed");')
        if tagged:
            body += [f'{api["result"]["tag"]} value = {expr};',
                     f'if (value.{result["tag"]} != {integer(result["equals"])}) return 0;',
                     f'*out = value.{result["payload"]}.{result["member"]};', "return 1;"]
        elif finish:
            body += [f"int rc = {expr};", *finish, "return rc;"]
        else:
            body.append(("" if c_result == "void" else "return ") + expr + ";")
        unit = [proto + " {", *("    " + line for line in body), "}"]
    row = dict(outcome="generated adapter" if wrap else "direct binding", external=external,
               local=name, declaration=declaration, prototype=proto + ";", unit=unit, tags=sorted(tags),
               records=records)
    if "accessors" in entry:
        add_accessors(surface["api"], symbol, entry, row)
    return row


def plan(report, contracts):
    surface = report["discovery"]
    planned = {}
    names, symbols = set(), set()
    layouts = {}
    for symbol, entry in contracts.items():
        for name, members in entry.get("reply", {}).get("text_records", {}).items():
            require(layouts.setdefault(name, members) == members,
                    f"{entry['source']}: functions.{symbol}.reply: inconsistent text record order for {name}")
        if "exclude" in entry:
            row = dict(outcome="rejection", reason=entry["exclude"])
        elif "manual" in entry:
            row = dict(outcome="manual adapter", reason=entry["manual"])
        elif "worker_for" in entry:
            target = entry["worker_for"]
            spec = contracts.get(target, {}).get("worker") if isinstance(target, str) else None
            require(isinstance(spec, dict) and any(spec.get(k) == symbol for k in ROLES),
                    f"{entry['source']}: functions.{symbol}: invalid worker_for decision")
            row = dict(outcome="generated adapter", worker_for=target)
        elif "event_for" in entry:
            target = entry["event_for"]
            spec = contracts.get(target, {}).get("events") if isinstance(target, str) else None
            require(isinstance(spec, dict) and symbol in (spec.get("stop"), spec.get("validate")),
                    f"{entry['source']}: functions.{symbol}: invalid event_for decision")
            row = dict(outcome="generated adapter", event_for=target)
        elif "events" in entry:
            try:
                row = event_adapter(surface, contracts, symbol)
            except ValueError as error:
                raise ValueError(f"{entry['source']}: functions.{symbol}.events: {error}") from error
            locals_ = set(row["exports"]) | {entry["events"]["name"] + "Dispatch"}
            require(not names.intersection(locals_) and not symbols.intersection(row["exports"].values()),
                    f"{entry['source']}: functions.{symbol}: duplicate event name")
            names.update(locals_)
            symbols.update(row["exports"].values())
        else:
            try:
                if "worker" in entry:
                    row = worker_adapter(surface, contracts, symbol)
                else:
                    row = lower(surface, symbol, entry)
            except ValueError as error:
                if "reply" in entry:
                    raise ValueError(f"{entry['source']}: functions.{symbol}.reply: {error}") from error
                if "worker" in entry:
                    raise ValueError(f"{entry['source']}: functions.{symbol}.worker: {error}") from error
                row = dict(outcome="rejection", reason=str(error))
            if "local" in row:
                exports = row.get("exports", {row["local"]: row["external"]})
                require(not names.intersection(exports) and not symbols.intersection(exports.values())
                        and len(set(exports.values())) == len(exports),
                        f"{entry['source']}: functions.{symbol}: duplicate binding name")
                names.update(exports)
                symbols.update(exports.values())
        planned[symbol] = row
    for symbol, entry in contracts.items():
        if "owner" in entry:
            try:
                cls, code = owner_class(symbol, surface["api"], contracts, planned)
                require(cls not in names, "duplicate owner name")
                names.add(cls)
                planned[symbol]["owner_code"] = code
            except ValueError as error:
                raise ValueError(f"{entry['source']}: functions.{symbol}.owner: {error}") from error
    return planned


def preview(report, contracts):
    for symbol, row in plan(report, contracts).items():
        contracts[symbol]["binding"] = {k: row[k] for k in ("outcome", "reason", "local", "external", "exports", "event_for", "worker_for")
                                        if k in row}
    return contracts


def render(module, header, report, contracts):
    planned = plan(report, contracts)
    tags = sorted({tag for row in planned.values() for tag in row.get("tags", [])})
    meo, prototypes, unit = [f"module {module};"], ["#include <stdint.h>", "#include <stddef.h>"], [
        f'#include "{header}"', '#include "bindings.h"']
    if any("helper" in row for row in planned.values()):
        unit += ["#include <limits.h>", "#include <stdlib.h>", "#include <string.h>"]
    records = {k: v for row in planned.values() for k, v in row.get("records", {}).items()}
    # Emit the reviewed definition once, in the pinned order. Only the
    # flat view pointer and its count are present in the C prototype.
    layouts = {name: members for entry in contracts.values()
               for name, members in entry.get("reply", {}).get("text_records", {}).items()}
    for name, members in layouts.items():
        meo.append(f'record {name} {{')
        meo.extend(f"    string {field};" for field in members)
        meo.append("}")
    for tag, definition in records.items():
        prototypes.append(tag + ";")
        meo.extend(definition.splitlines())
    for tag in tags:
        if tag in records:
            continue
        prototypes.append(tag + ";")
        meo.append(f'extern "C" struct Bound_{tag[7:]} as "{tag}";')
    rows = {}
    for symbol, row in planned.items():
        entry = contracts[symbol]
        origin = entry["source"]
        info = rows[symbol] = dict(source=origin, decision=f"functions.{symbol}", **entry["binding"])
        if "event_for" in row or "worker_for" in row:
            continue
        if "declaration" not in row:
            require("manual" in entry or "exclude" in entry,
                    f"{origin}: functions.{symbol}: {row['reason']}, explicitly exclude or use a manual adapter")
            continue
        require("\n" not in origin and "\r" not in origin, "invalid source path")
        note = f"// {origin} functions.{symbol}"
        for key in ("owner", "byte_adapter", "events", "accessors", "variadic", "worker", "reply"):
            if key in entry:
                info[key] = entry[key]
        info.update(meo_line=len(meo)+2, header_line=len(prototypes)+2)
        meo.extend([note, row["declaration"], *row.get("additional", [])])
        if "helper" in row:
            info["helper_line"] = len(meo) + 1
            meo.extend(row["helper"])
        prototypes.extend([note, row["prototype"], *row.get("headers", [])])
        if row["unit"]:
            info["unit_line"] = len(unit)+2
            unit.extend([note, *row["unit"]])
        if "exports" in row:
            info.update(meo_end=len(meo), header_end=len(prototypes), unit_end=len(unit))
    for symbol, row in planned.items():
        for key in ("event_for", "worker_for"):
            if key in row:
                rows[symbol]["unit_line"] = rows[row[key]]["unit_line"]
        if "owner_code" in row:
            rows[symbol]["owner_line"] = len(meo) + 1
            meo.extend(row["owner_code"])
    require(any("meo_line" in row for row in rows.values()), "no generated bindings selected")
    files = {file: ("\n".join(lines)+"\n").encode() for file, lines in
             ((f"src/{module}/bindings.meo", meo), ("bindings.h", prototypes), ("bindings.c", unit))}
    return files, rows
