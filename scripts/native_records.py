"""Reviewed record values and checked, call-scoped field access on native handles."""
from native_contracts import c_int, fields, require
from native_types import IDENT, SCALAR


def record(api, tag, union=False):
    prefix = "union " if union else "struct "
    row = api.get(tag, {})
    require(tag.startswith(prefix) and IDENT.fullmatch(tag[len(prefix):]) and
            row.get("layout") and row.get("fields") and not row.get("attributes"),
            f"expected a named, unpacked {prefix.strip()} with verified layout: {tag}")
    require(all(f["name"] and IDENT.fullmatch(f["name"]) and not f.get("attributes")
                for f in row["fields"]), f"anonymous or attributed field in {tag}")
    return row


def record_name(tag):
    return "Bound_" + tag[7:]


def declare(api, tag, declarations):
    """Emit complete records in dependency order. Never infer ownership from a field."""
    if tag in declarations:
        return
    row = record(api, tag)
    lines = [f'extern "C" struct {record_name(tag)} as "{tag}" {{']
    for field in row["fields"]:
        name = field["name"]
        info = field.get("type", {})
        require(info and not info["pointer_depth"] and not info["qualifiers"] and
                "unresolved" not in info,
                f"{tag}.{name} needs an adapter for its storage or qualification")
        if info["array_bounds"]:
            bounds = info["array_bounds"]
            base = info.get("base")
            byte = base == "unsigned char" and "uint8_t" in info["typedefs"]
            require((base == "int" or byte) and len(bounds) == 1 and
                    type(bounds[0]) is int and bounds[0] > 0,
                    f"{tag}.{name} needs a checked adapter for this array shape")
            spelling = ("uint8" if byte else "c_int") + f"[{bounds[0]}]"
        elif "tag" in info:
            declare(api, info["tag"], declarations)
            spelling = record_name(info["tag"])
        else:
            require(info.get("base") in SCALAR, f"unsupported scalar {tag}.{name}")
            spelling = SCALAR.get(info["spelling"], SCALAR[info["base"]])
        lines.append(f'    {spelling} {name} as "{name}";')
    declarations[tag] = "\n".join([*lines, "}"])


def checked_path(api, root, spec):
    """Resolve only named subobjects. Do not form an address until bounds and tag pass."""
    path = spec["path"]
    require(isinstance(path, list) and 1 <= len(path) <= 16 and
            all(isinstance(n, str) and IDENT.fullmatch(n) for n in path), "expected named field path")
    tag, expr, limit, width = root, "(*p)", None, None
    checks, guards = [], []
    union = False
    for i, name in enumerate(path):
        row = record(api, tag, union)
        layout = row["layout"]
        checks += [f'sizeof({tag}) * __CHAR_BIT__ == {layout["size_bits"]}',
                   f'_Alignof({tag}) * __CHAR_BIT__ == {layout["alignment_bits"]}']
        f = next((f for f in row["fields"] if f["name"] == name), None)
        require(f, f"missing field {tag}.{name}")
        expr += "." + name
        last = i == len(path) - 1
        if "width_bits" in f:
            width = f["width_bits"]
            require(last and 1 <= width <= 32 and f.get("representation") == "unsigned int"
                    and f["storage_bits"] == 32, "expected a named unsigned int bitfield")
            checks.append("sizeof(unsigned int) * __CHAR_BIT__ == 32")
            break
        checks.append(f'__builtin_offsetof({tag}, {name}) * __CHAR_BIT__ == {f["offset_bits"]}')
        t = f.get("type")
        require(t and not t["pointer_depth"] and not t["qualifiers"] and "unresolved" not in t,
                f"unexpected pointer or qualifier in {tag}.{name}")
        if t["array_bounds"]:
            require(last and len(t["array_bounds"]) == 1 and
                    type(t["array_bounds"][0]) is int and t["array_bounds"][0] > 0,
                    "expected one fixed scalar array bound")
            limit = t["array_bounds"][0]
            checks.append(f"sizeof({expr}) / sizeof({expr}[0]) == {limit}")
            guards.append(f"index >= {limit}")
            expr += "[index]"
        if last:
            require(t.get("base") == "int", "expected C int leaf")
            checks.append(f"__builtin_types_compatible_p(__typeof__(&{expr}), int *)")
            break
        tag = t.get("tag", "")
        if tag.startswith("union "):
            require(not union and i == 0 and len(path) == 2 and
                    isinstance(spec.get("tag"), str) and c_int(spec.get("equals")),
                    "union access requires a reviewed tag and value")
            key = spec["tag"]
            disc = next((f for f in row["fields"] if f["name"] == key), None)
            d = (disc or {}).get("type", {})
            require(d.get("base") == "int" and not d["pointer_depth"] and not d["array_bounds"]
                    and not d["qualifiers"], "expected an integer discriminator")
            checks.append(f'__builtin_offsetof({root}, {key}) * __CHAR_BIT__ == {disc["offset_bits"]}')
            checks.append(f"__builtin_types_compatible_p(__typeof__(&p->{key}), int *)")
            guards.append(f'p->{key} != ({spec["equals"]})')
            union = True
    require(union or not {"tag", "equals"}.intersection(spec), "unexpected union decision")
    return expr, limit, width, checks, guards


def add_accessors(api, symbol, entry, row):
    """Attach private functions to an already reviewed borrowed parameter."""
    specs = entry["accessors"]
    require(isinstance(specs, list) and specs, "expected field accessor decisions")
    exports = {row["local"]: row["external"]}
    additional, headers = [], []
    for spec in specs:
        fields(spec, ("parameter", "name", "path", "mode"), ("tag", "equals"))
        index, name = spec["parameter"], spec["name"]
        require(isinstance(name, str) and IDENT.fullmatch(name) and name[0].isalpha()
                and name not in exports, "invalid or duplicate accessor name")
        require(type(index) is int and 0 <= index < len(entry["parameters"]), "bad handle parameter")
        contract = entry["parameters"][index]["decision"]
        require(contract["kind"] == "borrow" and not contract["nullable"]
                and contract["direction"] == "inout", "expected an exclusive non-null mutable borrow")
        require(spec["mode"] in ("get", "set"), "expected get or set")
        getter = spec["mode"] == "get"
        tag = api[symbol]["parameters"][index]["tag"]
        expr, limit, width, checks, guards = checked_path(api, tag, spec)
        cname = "meo_field_" + name
        exports[name] = cname
        params = [tag + " *p"]
        local = ["c_inout " + record_name(tag) + " ownerValue"]
        if limit:
            params.append("size_t index")
            local.append("c_size_t indexValue")
        ctype, mtype = ("unsigned int", "c_unsigned_int") if width else ("int", "c_int")
        params.append(ctype + (" *out" if getter else " value"))
        local.append(("c_inout " if getter else "") + mtype + " valueData")
        proto = f'int {cname}({", ".join(params)})'
        headers.append(proto + ";")
        additional.append(f'extern "C" c_int {name}({", ".join(local)}) as "{cname}";')
        body = [proto + " {"]
        body.extend(f'    _Static_assert({check}, "{name} ABI changed");' for check in checks)
        if width and not getter and width < 32:
            guards.append(f"value > {(1 << width)-1}u")
        if getter:
            guards.insert(0, "!out")
        body.append("    if (" + " || ".join(["!p", *guards]) + ") return 0;")
        body.append(f"    *out = {expr};" if getter else f"    {expr} = value;")
        row["unit"].extend([*body, "    return 1;", "}"])
    row.update(exports=exports, additional=additional, headers=headers)
