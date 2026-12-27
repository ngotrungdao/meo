"""C type and layout facts from the installed target frontend. Never run a probe."""
import json
import re


# Preserve C ranks even on targets where several ranks have the same width.
SCALAR = {name: "c_" + name.replace(" ", "_") for name in (
    "char", "signed char", "unsigned char", "short", "unsigned short", "int",
    "unsigned int", "long", "unsigned long", "long long", "unsigned long long",
    "size_t", "ptrdiff_t", "intptr_t", "uintptr_t", "intmax_t", "uintmax_t")}
SCALAR.update({"_Bool": "bool", "float": "float32", "double": "float64"})
for width in (8, 16, 32, 64):
    for prefix in ("int", "uint"):
        SCALAR[f"{prefix}{width}_t"] = f"{prefix}{width}"


IDENT = re.compile(r"[A-Za-z_][A-Za-z_0-9]*")
INTEGERS = ("_Bool", "char", "signed char", "unsigned char", "short", "unsigned short",
            "int", "unsigned int", "long", "unsigned long", "long long", "unsigned long long")
PREFIX = "__meo_discover_"


def children(node, kind):
    return [item for item in node.get("inner", ()) if item["kind"] == kind]


def type_nodes(node):
    return [item for item in node.get("inner", ()) if item["kind"].endswith("Type")]


def describe(node):
    """Walk Clang's type tree. Keep adjusted parameter types and original bounds."""
    result = dict(spelling=node["type"]["qualType"], typedefs=[], pointer_depth=0,
                  qualifiers=[], array_bounds=[])
    while True:
        kind = node["kind"]
        nested = type_nodes(node)
        spelling = node["type"]["qualType"]
        if kind == "TypedefType":
            result["typedefs"].append(node["decl"]["name"])
        elif kind == "QualType":
            result["qualifiers"].append(dict(depth=result["pointer_depth"],
                                             qualifiers=node["qualifiers"]))
        elif kind == "PointerType":
            result["pointer_depth"] += 1
        elif kind in ("ConstantArrayType", "IncompleteArrayType", "VariableArrayType"):
            result["array_bounds"].append(node.get("size"))
        elif kind in ("DecayedType", "AdjustedType") and len(nested) == 2:
            result["declared"] = describe(nested[0])
            result["adjusted"] = nested[1]["type"]["qualType"]
        elif kind in ("FunctionProtoType", "FunctionNoProtoType"):
            result["function"] = dict(convention=node.get("cc", "unknown"),
                                      prototype=kind == "FunctionProtoType",
                                      variadic=node.get("variadic", False),
                                      result=describe(nested[0]),
                                      parameters=[describe(p) for p in nested[1:]])
            break
        elif kind in ("RecordType", "EnumType"):
            result["tag"] = spelling
            result["tag_kind"] = kind
            break
        elif kind == "BuiltinType":
            result["base"] = spelling
            if spelling in INTEGERS:
                result["integer_rank"] = spelling.removeprefix("unsigned ").removeprefix("signed ")
            break
        elif kind not in ("ElaboratedType", "ParenType", "TypeOfExprType", "TypeOfType",
                          "AttributedType", "MacroQualifiedType"):
            result["unresolved"] = kind
            break
        if not nested:
            result["unresolved"] = kind
            break
        node = nested[-1]
    return result


def layouts(tool, flags, location):
    # Offsets are in bits, including bitfields and anonymous union members.
    dump = tool.clang(*flags, "-fsyntax-only", "-Xclang", "-fdump-record-layouts-complete",
                      "-Xclang", "-fdump-record-layouts-simple", "-", source="")
    result = {}
    pattern = (r"Type: ([^\n]+)\s+Layout: <ASTRecordLayout\s+Size:(\d+)\s+DataSize:\d+\s+"
               r"Alignment:(\d+)\s+FieldOffsets: \[([0-9, ]*)\]>")
    for name, size, align, offsets in re.findall(pattern, dump):
        anonymous = re.search(r"\((?:unnamed|anonymous) at (.+):(\d+):(\d+)\)$", name)
        if anonymous:
            name = location(*anonymous.groups())
        layout = dict(size_bits=int(size), alignment_bits=int(align),
                      offsets_bits=[int(x) for x in offsets.split(",") if x])
        # Identical tag spellings in different scopes cannot safely be guessed.
        result[name] = layout if name not in result else None
    return result


def alias_tags(nodes):
    """Match an anonymous tag to its typedef by AST identity, never spelling."""
    aliases = {}
    for node in nodes:
        if node["kind"] != "TypedefDecl":
            continue
        inner = type_nodes(node)
        while inner and inner[0]["kind"] == "ElaboratedType":
            inner = type_nodes(inner[0])
        if inner and inner[0]["kind"] in ("RecordType", "EnumType"):
            decl = inner[0]["decl"]
            if not decl.get("name"):
                aliases[decl["id"]] = node["name"]
    return aliases


def probe_types(tool, flags, functions, records, enums):
    """Clang omits type trees from FunctionDecl and FieldDecl in JSON.

    Ask for them through unevaluated typeof expressions. Read one filtered
    typedef at a time and discard all process-local AST IDs.
    """
    probes, names = [], set()

    def add(key, expression):
        probes.append((key, expression))

    for name in functions:
        if IDENT.fullmatch(name):
            names.add(name)
            add(("function", name), f"__typeof__({name})")
    for tag, (spelling, fields) in records.items():
        if not spelling:
            continue
        names.add(spelling.split()[-1])
        for field in fields:
            name = field.get("name", "")
            if IDENT.fullmatch(name) and not field.get("isBitfield"):
                names.add(name)
                add(("field", tag, name), f"__typeof__((({spelling} *)0)->{name})")
            elif IDENT.fullmatch(name) and field.get("isBitfield"):
                # Taking the address or applying typeof to a bitfield is invalid.
                # Only expose a representation when Clang names it unambiguously.
                kind = field["type"].get("desugaredQualType", field["type"]["qualType"])
                if kind in INTEGERS:
                    add(("storage", tag, name), f"[1 + sizeof({kind}) * __CHAR_BIT__]")
    for tag, spelling in enums.items():
        if not spelling:
            continue
        names.add(spelling.split()[-1])
        # Enumerators often have type int even if the enum is unsigned.
        compatible = " + ".join(f"{i} * __builtin_types_compatible_p({spelling}, {ctype})"
                                for i, ctype in enumerate(INTEGERS, 1))
        for part, expr in (("representation", compatible), ("bytes", f"sizeof({spelling})"),
                           ("alignment", f"__alignof__({spelling})")):
            add((part, tag), f"[1 + ({expr})]")
    if not probes:
        return {}
    # A function-like macro may shadow a real declaration. Undefine it only
    # after parsing the header, in this disposable measurement translation unit.
    lines = [f"#undef {name}" for name in sorted(names)]
    for index, (_, expr) in enumerate(probes):
        identifier = PREFIX + str(index)
        lines.append(f"typedef int {identifier}{expr};" if expr.startswith("[")
                     else f"typedef {expr} {identifier};")
    data = tool.clang(*flags, "-Wno-deprecated-declarations", "-fsyntax-only",
                      "-Xclang", "-ast-dump=json", "-Xclang", "-ast-dump-filter",
                      "-Xclang", PREFIX, "-", source="\n".join(lines) + "\n")
    pos, decoder, facts = 0, json.JSONDecoder(), {}
    for i, (key, _) in enumerate(probes):
        pos = re.compile(r"\s*").match(data, pos).end()
        node, pos = decoder.raw_decode(data, pos)
        if node.get("name") != PREFIX + str(i) or node["kind"] != "TypedefDecl":
            raise ValueError(f"unexpected Clang type probe for {key}")
        tree = type_nodes(node)[0]
        if tree["kind"] == "ConstantArrayType":
            value = tree["size"] - 1
            if key[0] == "representation":
                value = INTEGERS[value - 1] if 1 <= value <= len(INTEGERS) else "unknown"
            facts[key] = value
        else:
            facts[key] = describe(type_nodes(tree)[-1])
    if data[pos:].strip():
        raise ValueError("ambiguous Clang type probe")
    return facts
