"""Package-only lowering of explicit resource groups and synchronous byte calls."""
from pathlib import Path

from native_contracts import const_pointee, fields, require
from native_types import IDENT


def identifier(value):
    return isinstance(value, str) and IDENT.fullmatch(value) and value[0].isalpha()


def owner_class(symbol, api, contracts, planned):
    """Generate the ordered owner, never infer a dependency from a handle type."""
    group = contracts[symbol]["owner"]
    fields(group, ("class", "fields"))
    name, members = group["class"], group["fields"]
    require(identifier(name) and isinstance(members, list) and members, "expected class and ordered fields")
    tags, decl, params, calls = {}, [], [], []
    for index, item in enumerate(members):
        fields(item, ("name", "factory"), ("parent",))
        field, factory = item["name"], item["factory"]
        require(identifier(field) and field not in tags,
                "expected a unique public field")
        require(identifier(factory) and (index or factory == symbol) and
                "local" in planned.get(factory, {}), f"{field}: expected a reviewed factory, root first")
        entry = contracts[factory]
        require(entry["call"]["decision"]["errors"] == "nonzero" and
                api[factory]["result"].get("base") == "int", f"{field}: expected C int status")
        arguments, output, dependency = [], None, ""
        for i, (p, t) in enumerate(zip(entry["parameters"], api[factory]["parameters"])):
            spec = p["decision"]
            if spec["kind"] == "owned":
                require(output is None and spec["transfer"] in ("zero", "always"),
                        f"{field}: expected one always or zero owned output")
                output = (spec, t["tag"])
                arguments.append("this?." + field)
            elif spec["kind"] == "borrow":
                parent = item.get("parent")
                require(isinstance(parent, str) and parent in tags and tags[parent] == t["tag"]
                        and not dependency, f"{field}: expected a matching earlier parent")
                dependency = f" dependsOn {parent}"
                arguments.append("this?." + parent)
            else:
                require(spec["kind"] == "value" and t.get("base") == "int",
                        f"{field}: unsupported factory argument")
                arg = f"parameter{index}_{i}"
                params.append("int64 " + arg)
                arguments.append(arg)
        require(output is not None, f"{field}: missing owned output")
        spec, tags[field] = output
        require(bool(dependency) == ("parent" in item) == ("parent" in spec),
                f"{field}: parent dependency disagrees with output contract")
        release = spec["release"]
        require("local" in planned[release] and contracts[release]["result"]["decision"]["kind"] == "void",
                f"{field}: expected a reviewed void release")
        decl.append(f"    embed NativeResource<{planned[release]['local']}> {field}{dependency};")
        calls += [f"            rc = {planned[factory]['local']}({', '.join(arguments)});",
                  f"            if (rc != 0 || !this?.{field}.isOpen()) {{",
                  "                if (rc != 0) { return rc; }",
                  "                return -2147483649;",
                  "            }"]
    active = " || ".join(f"this?.{key}.isOpen()" for key in tags)
    return name, [f"class {name} {{", *decl, "    void close() {",
                  *(f"        this?.{key}.close();" for key in reversed(tags)),
                  "    }", f"    int64 acquire({', '.join(params)}) {{",
                  f"        if ({active}) {{ return -2147483650; }}",
                  "        int64 rc = 0;", "        bool readyValue = false;",
                  "        try {", "            unsafe {", *("    " + line for line in calls),
                  "            }", "            readyValue = true;", "            return 0;",
                  "        } finally {", "            if (!readyValue) { this?.close(); }",
                  "        }", "    }", "}"]


def byte_adapter(symbol, api, entry):
    """Fixed byte transform with a separate capacity and an output count."""
    options = entry["byte_adapter"]
    fields(options, ("alignment",))
    alignment = options["alignment"]
    require(type(alignment) is int and alignment in (1, 2, 4, 8, 16), "unsupported byte alignment")
    name = entry.get("name", symbol)
    require(identifier(name), "invalid byte adapter name")
    specs = [p["decision"] for p in entry["parameters"]]
    types = api["parameters"]
    require([s["kind"] for s in specs[:5]] == ["buffer", "value", "buffer", "value", "output"]
            and all(s["kind"] == "value" for s in specs[5:])
            and entry["call"]["decision"]["errors"] == "nonzero"
            and specs[4]["commit"] == "zero", "expected byte transform with zero-success output count")
    for i in (0, 2):
        spec, t = specs[i], types[i]
        require(spec["direction"] == ("in" if i == 0 else "out") and not spec["nullable"]
                and spec["storage"] == "scoped" and spec["retention"] == "borrow"
                and spec["units"] == "bytes" and spec["capacity"] == {"parameter": i + 1}
                and t.get("base") == "unsigned char" and const_pointee(t) == (i == 0)
                and t["qualifiers"] == ([dict(depth=1, qualifiers="const")] if i == 0 else []),
                "expected scoped const input and writable output bytes with separate counts")
    require(all(t.get("base") == "int" for i, t in enumerate(types) if i not in (0, 2)),
            "expected C int counts and scalar arguments")
    extra = range(5, len(types))
    raw, external, result = "raw_" + name, "meo_wrap_" + symbol, "Result_" + name
    cparams = "".join(f", int a{i}" for i in extra)
    mparams = "".join(f", c_int aValue{i}" for i in extra)
    params = "".join(f", int64 aValue{i}" for i in extra)
    cargs = "".join(f", a{i}" for i in extra)
    args = "".join(f", aValue{i}" for i in extra)
    prototype = (f"int64_t {external}(const void *src, int64_t size, int64_t off, int64_t n, "
                 f"void *dst, int64_t space, int64_t at, int64_t cap, int *count{cparams})")
    declaration = (f'extern "C" int64 {raw}(const nativebuffer srcValue, int64 sizeValue, int64 offValue, int64 nValue, '
                   f'nativebuffer dstValue, int64 spaceValue, int64 atValue, int64 capValue, '
                   f'c_inout c_int countValue{mparams}) as "{external}";')
    helper = f"""class {result} {{
    int64 written;
    int64 {name}(const weak NativeBuffer srcView, int64 offValue, int64 nValue,
        weak NativeBuffer dstView, int64 atValue, int64 capValue{params}) {{
    int64 countValue = 0;
    unsafe {{
        int64 rc = {raw}(srcView, srcView.count(), offValue, nValue,
            dstView, dstView.count(), atValue, capValue, countValue{args});
        this?.written = countValue;
        return rc;
    }}
    }}
}}"""
    unit = f"""{prototype} {{
    if (!src || !dst || !count || src == dst ||
        off < 0 || off > size || n < 0 || n > INT_MAX || n > size - off ||
        at < 0 || at > space || cap < 0 || cap > INT_MAX || cap > space - at ||
        (uint64_t)size > SIZE_MAX || (uint64_t)space > SIZE_MAX) return -2147483649LL;
    const unsigned char *input = (const unsigned char *)src + off;
    unsigned char *output = (unsigned char *)dst + at;
    uintptr_t a = (uintptr_t)input, b = (uintptr_t)output;
    if (n && cap && (a <= b ? b - a < (uint64_t)n : a - b < (uint64_t)cap)) return -2147483649LL;
    if ((uintptr_t)input % {alignment} || (uintptr_t)output % {alignment}) return -2147483649LL;
    unsigned char *stage = calloc(cap ? (size_t)cap : 1, 1);
    if (!stage) return -2147483650LL;
    int64_t status = -2147483649LL;
    if ((uintptr_t)stage % {alignment} == 0) {{
        int written = -1;
        status = {symbol}(input, (int)n, stage, (int)cap, &written{cargs});
        if (!status) {{
            if (written < 0 || written > cap) status = -2147483651LL;
            else {{
                if (written) memcpy(output, stage, (size_t)written);
                *count = written;
            }}
        }}
    }}
    free(stage);
    return status;
}}"""
    return dict(outcome="generated adapter", local=name, external=external, tags=[],
                declaration=declaration, prototype=prototype + ";", helper=helper.splitlines(),
                unit=unit.splitlines())


def support_header(prefix, slots):
    require(identifier(prefix), "expected an identifier prefix")
    require(type(slots) is int and 1 <= slots <= 65536, "expected 1 through 65536 registry slots")
    template = Path(__file__).with_name("native_support.h.in").read_text(encoding="utf8")
    return template.replace("SLOT_COUNT", str(slots)).replace("ns_", "meo_" + prefix + "_").encode()
