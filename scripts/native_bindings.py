"""Lower reviewed C signatures into private Meo declarations and narrow C wrappers."""
from native_contracts import const_pointee, macro_prototype, require
from native_types import IDENT, SCALAR
from native_resources import byte_adapter, owner_class
from native_events import adapter as event_adapter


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
    if kind == "buffer":
        require(spec["storage"] == "temporary", "requires stable or scoped buffer support")
        return "const char *", "cstring"
    if kind == "output":
        return "int *", "c_inout c_int"
    require(kind in ("owned", "release", "borrow", "take") and not (result and kind == "borrow"),
            f"{kind} requires a manual adapter")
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
    require(spec["direction"] == "inout" and not spec["nullable"],
            "this handle borrow requires a non-null inout contract")
    return tag + " *", "c_inout " + name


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
    if "byte_adapter" in entry:
        return byte_adapter(symbol, api, entry)
    result = entry["result"]["decision"]
    tagged = result["kind"] == "tagged"
    checks, tags, body, finish, args, params, meo = [], set(), [], [], [], [], []
    if tagged:
        checks = tagged_result(surface["api"], api["result"], result)
        c_result, m_result = "int", "c_int"
    else:
        c_result, m_result = lower_type(api["result"], result, result=True)
        if result["kind"] == "owned":
            tags.add(api["result"]["tag"])
    wrap = macro or api.get("requires_wrapper") or tagged
    for i, (ctype, contract) in enumerate(zip(api["parameters"], entry["parameters"])):
        spec = contract["decision"]
        kind = spec["kind"]
        if kind in ("omit-output", "constant"):
            wrap = True
            args.append("((void *)0)" if kind == "omit-output" else integer(spec["value"]))
            continue
        c_name, m_name = lower_type(ctype, spec, status=c_result != "void")
        if "tag" in ctype:
            tags.add(ctype["tag"])
        param = f"arg{i}"
        params.append(f"{c_name} {param}")
        meo.append(f"{m_name} v_arg{i}")
        if kind == "output":
            wrap = True
            body.append(f"int slot{i} = 0;")
            args.append(f"&slot{i}")
            condition = {"zero": "rc == 0", "nonzero": "rc != 0", "always": "1"}[spec["commit"]]
            finish.append(f"if ({condition}) *{param} = slot{i};")
        else:
            args.append(param)
    if tagged:
        params.append("int *out")
        meo.append("c_inout c_int v_member")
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
    return dict(outcome="generated adapter" if wrap else "direct binding", external=external,
                local=name, declaration=declaration, prototype=proto + ";", unit=unit, tags=sorted(tags))


def plan(report, contracts):
    surface = report["discovery"]
    planned = {}
    names, symbols = set(), set()
    for symbol, entry in contracts.items():
        if "exclude" in entry:
            row = dict(outcome="rejection", reason=entry["exclude"])
        elif "manual" in entry:
            row = dict(outcome="manual adapter", reason=entry["manual"])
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
                row = lower(surface, symbol, entry)
            except ValueError as error:
                row = dict(outcome="rejection", reason=str(error))
            if "local" in row:
                require(row["local"] not in names and row["external"] not in symbols,
                        f"{entry['source']}: functions.{symbol}: duplicate binding name")
                names.add(row["local"])
                symbols.add(row["external"])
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
        contracts[symbol]["binding"] = {k: row[k] for k in ("outcome", "reason", "local", "external", "exports", "event_for")
                                        if k in row}
    return contracts


def render(module, header, report, contracts):
    planned = plan(report, contracts)
    tags = sorted({tag for row in planned.values() for tag in row.get("tags", [])})
    meo, prototypes, unit = [f"module {module};"], ["#include <stdint.h>", "#include <stddef.h>"], [
        f'#include "{header}"', '#include "bindings.h"']
    if any("helper" in row for row in planned.values()):
        unit += ["#include <limits.h>", "#include <stdlib.h>", "#include <string.h>"]
    for tag in tags:
        prototypes.append(tag + ";")
        meo.append(f'extern "C" struct Bound_{tag[7:]} as "{tag}";')
    rows = {}
    for symbol, row in planned.items():
        entry = contracts[symbol]
        origin = entry["source"]
        info = rows[symbol] = dict(source=origin, decision=f"functions.{symbol}", **entry["binding"])
        if "event_for" in row:
            continue
        if "declaration" not in row:
            require("manual" in entry or "exclude" in entry,
                    f"{origin}: functions.{symbol}: {row['reason']}, explicitly exclude or use a manual adapter")
            continue
        require("\n" not in origin and "\r" not in origin, "invalid source path")
        note = f"// {origin} functions.{symbol}"
        for key in ("owner", "byte_adapter", "events"):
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
        if "event_for" in row:
            rows[symbol]["unit_line"] = rows[row["event_for"]]["unit_line"]
        if "owner_code" in row:
            rows[symbol]["owner_line"] = len(meo) + 1
            meo.extend(row["owner_code"])
    require(any("meo_line" in row for row in rows.values()), "no generated bindings selected")
    files = {file: ("\n".join(lines)+"\n").encode() for file, lines in
             ((f"src/{module}/bindings.meo", meo), ("bindings.h", prototypes), ("bindings.c", unit))}
    return files, rows
