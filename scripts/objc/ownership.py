"""Reviewed, sealed MRC owners. No changes to the Meo parser or runtime."""
import re

from . import blocks, delegates

RESULTS = {"NSReturnsRetainedAttr": "owned", "NSReturnsNotRetainedAttr": "borrowed",
           "NSReturnsAutoreleasedAttr": "autoreleased"}
FAMILY = re.compile(r"^_*(alloc|new|mutableCopy|copy|init|retain|release|autorelease|dealloc)(?![a-z])")
REJECT = -4294967296   # Outside the entire domain of a C int.
THREW = REJECT + 1


def configure(owners, ident):
    if not isinstance(owners, dict):
        raise ValueError("expected reviewed Objective-C owners")
    for owner, spec in owners.items():
        if (not ident.fullmatch(owner) or not isinstance(spec, dict) or spec.get("release") != "release"
                or set(spec) - {"release", "snapshot", "superclass", "delegate"}):
            raise ValueError(f"{owner}: unknown release contract, require NSObject release")
        delegates.configure(owner, spec, ident)
        if "snapshot" in spec:
            pair = spec["snapshot"]
            if (not isinstance(pair, list) or len(pair) != 2
                    or not all(isinstance(n, str) and ident.fullmatch(n) for n in pair)
                    or pair[0] == pair[1]):
                raise ValueError(f"{owner}: expected a data and length selector pair")


def classify(row, spec, interface):
    """Use only AST attributes and exact spellings. Never infer a +0 retention policy."""
    name, owner = row["name"], row["owner"]
    match = FAMILY.match(name)
    family = match[1] if match else None
    attrs = [a["kind"] for a in row["attributes"]]
    claims = [RESULTS[a] for a in attrs if a in RESULTS]
    consumed = [i for i, p in enumerate(row["parameters"])
                if any(a["kind"] == "NSConsumedAttr" for a in p["attributes"])]
    result = row["result"]["spelling"]
    annotated = re.fullmatch(rf"(?:{owner} \*|instancetype) (_Nullable|_Nonnull)", result)
    inferred = family in ("alloc", "new", "copy", "mutableCopy", "init")
    obligation = claims[0] if claims else "owned" if inferred else "unknown"
    row["lifetime"] = dict(family=family, result=obligation, consumed=consumed,
                           consumes_self=family == "init" or "NSConsumesSelfAttr" in attrs,
                           nullable=annotated[1] == "_Nullable" if annotated else None)
    issues = row["blockers"]
    if len(claims) > 1 or (inferred and obligation != "owned"):
        issues.append("conflicting result ownership")
    if not spec:
        if family:
            issues.append("object method family")
        return
    instance = row["receiver"] == "instance"
    params = row["parameters"]
    types = [p["type"]["canonical"] for p in params]
    if interface.get("superclass") != spec.get("superclass", "NSObject") or any(
            a["kind"] != "ObjCSubclassingRestrictedAttr" for a in interface["attributes"]):
        issues.append("requires reviewed NSObject release")
    if family and family not in ("new", "copy", "mutableCopy", "init"):
        issues.append("unsupported object method family")
    if row["shape"] and not family:
        row["managed_receiver"] = instance
        return
    # Replace only the two generic scalar gates. Preserve all structural rejections.
    if (issues and set(issues) - {"unsupported ABI or ownership", "declaration attributes need review"}
            or any(a not in RESULTS for a in attrs)
            or any(a["kind"] != "NSConsumedAttr" for p in params for a in p["attributes"])):
        return
    op = None
    pair = spec.get("snapshot", [])
    if consumed:
        if (not family and not instance and len(params) == 1 and not attrs
                and params[0]["type"]["spelling"] == owner + " * _Nonnull"
                and row["result"]["canonical"] == "int"):
            op = "consume"
    elif name in pair and instance and not params and not attrs and not family:
        if name == pair[0] and result in ("const unsigned char * _Nullable", "const unsigned char * _Nonnull"):
            op = "snapshot"
            row["length"] = pair[1]
        elif name == pair[1] and row["result"]["canonical"] == "unsigned long":
            op = "extent"
    elif (instance and not family and not attrs and row["result"]["canonical"] == "int"
          and len(params) == 1 and params[0]["type"]["spelling"] == "const unsigned char * _Nullable"):
        op = "byte"
    elif (instance and not family and annotated and annotated[1] == "_Nullable"
          and obligation == "borrowed" and types == ["_Bool"]):
        op = "identity"
    elif annotated and obligation == "unknown":
        issues.append("unknown result lifetime")
    elif annotated and (not types or types == ["long"]):
        if family == "init" and instance:
            op = "initialize"
        elif family in ("copy", "mutableCopy") and instance and not types:
            op = "copy"
        elif (family == "new" and not instance) or not family:
            op = "acquire" if obligation == "owned" else "retain"
    if op:
        issues.clear()
        row["operation"] = op
        row["shape"] = "MRC_" + op.upper()
        if op == "retain":
            row["suggested"] = "mb_retain_" + row["suggested"][3:]
    elif family:
        issues.append("unsupported object method family")


def check_pairs(rows, owners):
    for owner, spec in owners.items():
        if not any(r.get("owner") == owner and r.get("kind") == "ObjCInterfaceDecl"
                   and not r["forward"] for r in rows):
            raise ValueError(f"{owner}: missing owner declaration")
        if "snapshot" in spec:
            for name, op in zip(spec["snapshot"], ("snapshot", "extent")):
                if not any(r.get("owner") == owner and r["name"] == name and
                           r.get("operation") == op and not r["blockers"] for r in rows):
                    raise ValueError(f"{owner}.{name}: missing or unsupported snapshot contract")


def contract(row, draft):
    op = row.get("operation")
    if not op and not row.get("managed_receiver"):
        return draft
    owner = row["owner"]
    c = draft["contract"]
    release = "mb_release_" + owner
    c.update(owner=owner, release=release, cleanup="main, no throw, no callbacks, no strong cycles",
             receiver="borrow open typed owner" if row["receiver"] == "instance" else "runtime class")
    if op in ("acquire", "retain", "copy", "initialize"):
        c["result"].update(ownership=row["lifetime"]["result"], nullable=row["lifetime"]["nullable"],
                           retention="retain before drain" if op == "retain" else "adopt +1",
                           release=release, publication="closed typed output, zero status")
        if op == "initialize":
            c["receiver"] = "fresh alloc, init consumes self on every exit including nil, replacement and throw"
        if op == "copy":
            c["result"]["copy"] = "independent instance, reject alias"
    elif op == "byte":
        c["parameters"][0].update(ownership="nullable one-byte input", retention="during call only")
    elif op == "identity":
        c["result"].update(ownership="borrowed", retention="compare receiver identity inside pool",
                           rejection="distinct object", nullable=True)
    elif op == "consume":
        c["parameters"][0].update(ownership="consume +1 on entry including failure and exception",
                                  release="callee", retention="transfer")
        c["errors"] = f"raw C int, {REJECT} before entry, {THREW} consumed exception"
    elif op == "snapshot":
        c["result"].update(ownership="borrowed", retention="copy before drain", release="mb_free_bytes",
                           length=row["length"], stability="length then data, stable through copy")
    elif op == "extent":
        c["result"].update(ownership="value", use="snapshot companion only")
    return draft


def declare(header, meo, native, spec, selected):
    owners = sorted({r["owner"] for r, _ in selected if r["owner"] in spec.get("owners", {})})
    native.extend(['#include "owners.h"', '#ifndef __OBJC__'])
    for owner in sorted(set(owners) | set(spec.get("blocks", {}))):
        native.append(f"typedef struct {owner} {owner};")
    native.append("#endif")
    listeners = {r["owner"]: r for r, _ in selected if r.get("operation") == "attach"}
    if listeners or any("inheritance" in r for r, _ in selected):
        native.append('#include "delegates.h"')
    for owner, row in listeners.items():
        delegates.declare(native, spec["module"], row)
    for owner in owners:
        tag = "MbOwner_" + owner
        header.append(f"struct {tag};")
        meo.append(f'extern "C" struct {tag};')
        field = f" MbListener_{owner} *listener;" if owner in listeners else ""
        native.append(f"struct {tag} {{ {owner} *object;{field} }};")
    if spec.get("blocks"):
        blocks.declare(native, spec["module"])
    if "control" in spec:
        native.extend(['#ifndef __OBJC__', f'#include "{spec["control"]}"', '#endif'])
    for owner in owners:
        tag = "MbOwner_" + owner
        proto = f"MB_API int mb_release_{owner}(struct {tag} *box)"
        header.append(proto + ";")
        meo.append(f'extern "C" c_int mb_release_{owner}(c_release_if_nonzero c_inout {tag} ownerValue);')
        if owner in listeners:
            delegates.cleanup(native, owner, listeners[owner]["delegate"])
        native.append(proto + " {")
        if owner in listeners:
            native.append(f"    mb_revoke_{owner}(box);")
        native.extend(["    int status = MB_CLOSE_STATUS(box->object);",
                       "    MB_DROP(box->object);",
                       "    mb_retire(box);",
                       "    return status;",
                       "}"])
    if any(r.get("operation") == "snapshot" for r, _ in selected):
        header.extend(["MB_API void mb_free_bytes(unsigned char *bytes);",
                       "MB_API int64_t mb_byte_count(unsigned char *bytes);"])
        meo.extend(['extern "C" void mb_free_bytes(c_inout uint8 bytesValue);',
                    'extern "C" int64 mb_byte_count(c_inout uint8 bytesValue);'])
        native.extend(['#include <stddef.h>', '#include "snapshot.inc"'])


def render(row, name, header, meo, native):
    op, owner, selector = row["operation"], row["owner"], row["name"]
    instance = row["receiver"] == "instance"
    tag = "MbOwner_" + owner
    init = op == "initialize"
    borrow = instance and not init
    control = "mc_" + row["suggested"][3:]
    if op == "extent":
        return  # Its one use is emitted inside the paired snapshot.
    if op in ("identity", "byte"):
        identity = op == "identity"
        encoding = "@20@0:8B16" if identity else "i24@0:8r*16"
        c_args, m_args = ("", "") if identity else (", unsigned char value", ", uint8 valueData")
        proto = f"MB_API struct MbAnswer {name}(struct {tag} *box, _Bool present{c_args})"
        header.append(proto + ";")
        meo.append(f'extern "C" MbAnswer {name}(c_inout {tag} ownerValue, bool presentValue{m_args});')
        native.extend([proto + " {", "    struct MbAnswer answer = {0};",
            "    if (!MB_THREAD()) return (struct MbAnswer){.status=MD_THREAD};",
            f"    if (!box || !MB_INSTANCE(box->object, {owner})) return (struct MbAnswer){{.status=MD_RECEIVER}};",
            "    MB_BEGIN", f'        answer.status = mb_check("{owner}", "{selector}", 1, "{encoding}");',
            "        if (!answer.status) {"])
        if identity:
            native.extend([f"            {owner} *item = MB_CALL([box->object {selector}present], {control}(box->object, present));",
                           "            if (item && item != box->object) answer.status = MD_RECEIVER;",
                           "            else answer.integer = item != NULL;"])
        else:
            native.extend(["            const unsigned char *input = present ? &value : NULL;",
                           f"            answer.integer = MB_CALL([box->object {selector}input], {control}(box->object, input));"])
        native.extend(["        }", "    MB_END(answer.status = MD_EXCEPTION);", "    return answer;", "}"])
        return
    if op == "consume":
        header.append(f"MB_API int64_t {name}(struct {tag} *box);")
        meo.append(f'extern "C" int64 {name}(c_take_if_ne({REJECT}) {tag} ownerValue);')
        native.extend(f"""MB_API int64_t {name}(struct {tag} *box) {{
    if (!MB_THREAD() || !box || !MB_INSTANCE(box->object, {owner})) return {REJECT}LL;
    int64_t result = {REJECT}LL;
    MB_BEGIN
        if (mb_check("{owner}", "{selector}", 0, "i24@0:8@16") == MD_OK && !MB_FAIL(transfer)) {{
            /* The reviewed callee takes the +1 even on a nonzero result or
               exception. Do not consult the object again after dispatch. */
            MB_EVENT(transfer);
            result = {THREW}LL;
            result = MB_CALL([{owner} {selector}box->object], {control}(box->object));
        }}
    MB_END((void)0);
    if (result != {REJECT}LL) mb_retire(box);
    return result;
}}""".splitlines())
        return
    if op == "snapshot":
        length = row["length"]
        proto = f"MB_API int {name}(struct {tag} *box, unsigned char **out)"
        header.append(proto + ";")
        meo.append(f'extern "C" c_int {name}(c_inout {tag} ownerValue, c_owned_out_if_zero uint8 outValue);')
        native.extend(f"""{proto} {{
    if (!MB_THREAD()) return MD_THREAD;
    if (!box || !out || !MB_INSTANCE(box->object, {owner})) return MD_RECEIVER;
    int status;
    unsigned char *copy = NULL;
    MB_BEGIN
        status = mb_check("{owner}", "{length}", 1, "Q16@0:8");
        if (!status) status = mb_check("{owner}", "{selector}", 1, "r*16@0:8");
        if (!status) {{
            uint64_t n = MB_CALL([box->object {length}], mc_{owner}_i_{length}(box->object));
            if (n > INT64_MAX) status = MD_RANGE;
            else {{
                const unsigned char *bytes = MB_CALL([box->object {selector}], {control}(box->object));
                status = mb_copy_bytes(n, bytes, &copy);
            }}
        }}
    MB_END(status = MD_EXCEPTION);
    if (!status) *out = copy;
    return status;
}}""".splitlines())
        return
    args, params, ctrl = [], [], []
    if borrow:
        args.append(f"struct {tag} *source")
        params.append(f"c_inout {tag} sourceValue")
        ctrl.append("source->object")
    if init:
        ctrl.append("raw")
    value = ""
    if row["parameters"]:
        args.append("int64_t value")
        params.append("int64 valueData")
        ctrl.append("value")
        value = "value"
    args.append(f"struct {tag} **out")
    params.append(f"c_owned_out_if_zero {tag} outValue")
    proto = f'MB_API int {name}({", ".join(args)})'
    header.append(proto + ";")
    meo.append(f'extern "C" c_int {name}({", ".join(params)});')
    encoding = "@24@0:8q16" if value else "@16@0:8"
    receiver = "raw" if init else "source->object" if borrow else owner
    message = f"MB_CALL([{receiver} {selector}{value}], {control}({', '.join(ctrl)}))"
    native.extend([proto + " {",
                   "    if (!MB_THREAD()) return MD_THREAD;",
                   "    if (!out) return MD_RECEIVER;"])
    if borrow:
        native.append(f"    if (!source || !MB_INSTANCE(source->object, {owner})) return MD_RECEIVER;")
    native.extend(f"""    struct {tag} *box = mb_prepare(sizeof *box);
    if (!box) return MD_MEMORY;
    *box = (struct {tag}){{0}};
    {owner} *object = NULL;
    int status;
    MB_BEGIN
        status = mb_check("{owner}", "{selector}", {int(instance)}, "{encoding}");
        if (!status) {{""".splitlines())
    if init:
        native.extend(f"""            {owner} *raw = MB_CALL([{owner} alloc], mc_alloc_{owner}());
            if (!raw) status = MD_MEMORY;
            else if (!MB_INSTANCE(raw, {owner})) {{
                MB_DROP(raw);
                status = MD_RECEIVER;
            }} else if (MB_FAIL(initialize)) {{
                MB_DROP(raw);
                status = MD_MEMORY;
            }} else {{
                object = {message};
            }}""".splitlines())
    elif op == "retain":
        native.extend(f"""            {owner} *borrowed = {message};
            if (borrowed && !MB_INSTANCE(borrowed, {owner})) status = MD_RECEIVER;
            else if (borrowed && MB_FAIL(retain)) status = MD_MEMORY;
            else if (borrowed) {{
                object = MB_RETAIN(borrowed);
                MB_EVENT(retain);
            }}""".splitlines())
    else:
        native.append(f"            object = {message};")
    native.append(f"            if (object && !MB_INSTANCE(object, {owner})) status = MD_RECEIVER;")
    if op == "copy":
        native.append("            if (object == source->object) status = MD_RECEIVER;")
    if not row["lifetime"]["nullable"]:
        native.append("            if (!status && !object) status = MD_RECEIVER;")
    native.extend("""            if (!status && object && MB_FAIL(publish)) status = MD_MEMORY;
        }
    MB_END(status = MD_EXCEPTION);
    if (status || !object) {
        if (object) MB_DROP(object);
        mb_retire(box);
        if (!status) *out = NULL;
    } else {
        box->object = object;
        *out = box;
    }
    return status;
}""".splitlines())
