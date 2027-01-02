"""Closed superclass projections and synchronous native-only delegate contracts."""
from copy import deepcopy
import re


def configure(owner, spec, ident):
    if "superclass" in spec:
        base = spec["superclass"]
        if not isinstance(base, str) or not ident.fullmatch(base) or base in (owner, "NSObject"):
            raise ValueError(f"{owner}: invalid reviewed superclass")
    if "delegate" not in spec:
        return
    d = spec["delegate"]
    if (not isinstance(d, dict) or set(d) != {"protocol", "attach", "detach", "retention", "reply"}
            or not isinstance(d["protocol"], str) or not ident.fullmatch(d["protocol"])
            or d["retention"] not in ("weak", "retained")
            or any(not isinstance(d[k], str) or not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*:", d[k])
                   for k in ("attach", "detach"))
            or d["attach"] == d["detach"]
            or d["reply"] is not None and (type(d["reply"]) is not int or not -(2**31) <= d["reply"] < 2**31)):
        raise ValueError(f"{owner}: unsupported delegate contract")


def require(row, condition, message):
    if not condition:
        span = row["span"]
        raise ValueError("{}:{}:{} {}: {}".format(span["file"], *span["start"], row["name"], message))


def protocol(rows, name, site):
    declarations = [r for r in rows if r["kind"] == "ObjCProtocolDecl" and r["name"] == name and not r["forward"]]
    require(site, len(declarations) == 1, "expected one reviewed delegate protocol")
    decl = declarations[0]
    methods = [r for r in rows if r.get("owner") == name and r.get("container") == "ObjCProtocolDecl"]
    require(decl, len(methods) == 2 and not decl["attributes"] and not decl["protocols"],
            "expected one required notification and one optional reply")
    notice, reply = methods
    # Clang JSON does not expose @optional. Accept literal gaps between the
    # two AST declarations only. Never infer a requirement from method order.
    pattern = (rf"@protocol\s+{name}\s*(?:@required\s*)?" + re.escape(notice["declaration"])
               + r"\s*@optional\s*" + re.escape(reply["declaration"]) + r"\s*@end")
    require(decl, re.fullmatch(pattern, decl["protocol_source"]), "unverified required/optional protocol layout")
    for row, shape, required in ((notice, "MD_VOID_LONG", True), (reply, "MD_INT", False)):
        require(row, row["blockers"] == ["requires a sealed interface"] and row["receiver"] == "instance"
                and not row["implicit"] and row["shape"] == shape, "unsupported protocol method")
        row["required"] = required
    return notice["name"], reply["name"]


def extend(rows, owners):
    """Expose fixed base methods through the exact sealed leaf's existing owner."""
    def methods(name):
        return {r["name"]: r for r in rows if r.get("owner") == name and r.get("receiver") == "instance"
                and r["container"] == "ObjCInterfaceDecl"}

    interfaces = [r for r in rows if r["kind"] == "ObjCInterfaceDecl" and not r["forward"]]
    for name, spec in owners.items():
        if not ("superclass" in spec or "delegate" in spec):
            continue
        leaf = next(r for r in interfaces if r["name"] == name)
        base = spec.get("superclass", "NSObject")
        require(leaf, leaf["superclass"] == base and
                [a["kind"] for a in leaf["attributes"]] == ["ObjCSubclassingRestrictedAttr"],
                "expected sealed class with reviewed superclass")
        direct = methods(name)
        if "superclass" in spec:
            parents = [r for r in interfaces if r["name"] == base]
            require(leaf, len(parents) == 1 and parents[0]["superclass"] == "NSObject"
                    and not parents[0]["attributes"], "unverified superclass chain")
            for selector, source in methods(base).items():
                target = direct.get(selector)
                if source["blockers"] != ["requires a sealed interface"] or not source["shape"]:
                    if target and not target["blockers"]:
                        target["blockers"].append("unverified superclass method")
                    continue
                if target:
                    require(target, source["shape"] == target["shape"] and not target["blockers"],
                            "incompatible override")
                else:
                    target = deepcopy(source)
                    target.update(id=len(rows), owner=name, managed_receiver=True, blockers=[],
                                  suggested=f'mb_{name}_i_{selector.replace(":", "_")}')
                    rows.append(target)
                target["inheritance"] = dict(superclass=base, declaration=source["id"],
                                             override=selector in direct)
        if "delegate" not in spec:
            continue
        d = spec["delegate"]
        notification, reply = protocol(rows, d["protocol"], leaf)
        for role, result in (("attach", "int"), ("detach", "void")):
            m = direct.get(d[role])
            require(leaf, m is not None, f"missing delegate {role} method")
            require(m, m["blockers"] == ["unsupported ABI or ownership"] and not m["implicit"]
                    and m["result"]["canonical"] == result and len(m["parameters"]) == 1
                    and m["parameters"][0]["type"]["spelling"] == f'id<{d["protocol"]}> _Nonnull',
                    f"invalid delegate {role} signature")
            m.update(operation=role, blockers=[], shape="DELEGATE_" + role.upper(),
                     delegate=dict(d, notification=notification, optional=reply))
        # An object copied into a second box, or consumed behind this box,
        # would bypass its one registration and revoke-before-release rule.
        for r in rows:
            if r.get("owner") != name or "receiver" not in r:
                continue
            r["delegate_owner"] = True
            if r.get("operation") in ("retain", "copy", "consume") or (
                    r.get("operation") == "acquire" and r["lifetime"]["family"] != "new"):
                r["blockers"].append("delegate requires a fresh, exclusive native owner")


def contract(row, draft):
    c = draft["contract"]
    if "inheritance" in row:
        c["inheritance"] = row["inheritance"]
    if row.get("delegate_owner"):
        if row.get("operation") in ("acquire", "initialize"):
            c["result"]["identity"] = "fresh exclusive provider, not a shared instance"
        c["cleanup"] = "main, revoke before nonthrowing synchronous detach, no allocation or Meo entry"
    if "delegate" in row:
        d = row["delegate"]
        c.update(delegate=dict(d, owner="native box", delivery="native only, main thread",
                               activation="after successful attach and previous detach",
                               replacement="old and staged registrations may coexist until commit",
                               immediate="native constant when active, zero while muted",
                               failure="no registration or retained access on failure or exception",
                               expiry="revoke before detach, pending calls need their own retain"))
        c["parameters"][0].update(ownership="private delegate", retention=d["retention"],
                                  release="detach, then drop box reference")
    return draft


def validate(selected, owners):
    for owner, spec in owners.items():
        if "delegate" not in spec:
            continue
        chosen = [r for r, _ in selected if r["owner"] == owner]
        if chosen:
            require(chosen[0], {"attach", "detach"} <= {r.get("operation") for r in chosen},
                    "review both delegate operations")


def declare(native, module, row):
    d, owner = row["delegate"], row["owner"]
    cls = f"Mb_{module}_{owner}_Delegate"
    notice, optional = d["notification"], d["optional"]
    method = "" if d["reply"] is None else (
        f'- (int){optional} {{ return mb_reply(&state, {d["reply"]}); }}')
    native.extend(f"""#ifdef __OBJC__
__attribute__((objc_subclassing_restricted))
@interface {cls} : NSObject <{d['protocol']}> {{
    @public MbListenerState state;
}}
@end
@implementation {cls}
- (void){notice}(long)value {{ mb_changed(&state, value); }}
{method}
- (void)dealloc {{ MB_EVENT(listener_close); [super dealloc]; }}
@end
#else
typedef MbPortableListener {cls};
#endif
typedef {cls} MbListener_{owner};""".splitlines())


def cleanup(native, owner, d):
    # Invoke the reviewed non-throwing unregister directly. Teardown may
    # run after allocation failure and must not look up or allocate storage.
    native.extend(f"""static void mb_revoke_{owner}(struct MbOwner_{owner} *box) {{
    MbListener_{owner} *old = box->listener;
    if (!old) return;
    box->listener = NULL;
    old->state.active = 0;
    MB_CALL([box->object {d["detach"]}old], mc_{owner}_detach(box->object, old));
    MB_LISTENER_DROP(old);
}}""".splitlines())


def render(row, name, header, meo, native):
    d, owner = row["delegate"], row["owner"]
    tag = "MbOwner_" + owner
    proto = f"MB_API int {name}(struct {tag} *box)"
    header.append(proto + ";")
    meo.append(f'extern "C" c_int {name}(c_inout {tag} ownerValue);')
    native.extend([proto + " {", "    if (!MB_THREAD()) return MD_THREAD;",
                   f"    if (!box || !MB_INSTANCE(box->object, {owner})) return MD_RECEIVER;"])
    if row["operation"] == "detach":
        native.extend([f"    mb_revoke_{owner}(box);", "    return MD_OK;", "}"])
        return
    implemented, answer = int(d["reply"] is not None), d["reply"] or 0
    native.extend(f"""    MbListener_{owner} *next = NULL;
    int status;
    MB_BEGIN
        status = mb_check("{owner}", "{d['attach']}", 1, "i24@0:8@16");
        if (!status) status = mb_check("{owner}", "{d['detach']}", 1, "v24@0:8@16");
#ifdef __OBJC__
        if (!status) status = mb_check_listener([MbListener_{owner} class], @protocol({d['protocol']}),
            @selector({d["notification"]}), @selector({d["optional"]}), {implemented});
#endif
        if (!status) {{
            if (!MB_FAIL(listener)) {{
#ifdef __OBJC__
                next = [[MbListener_{owner} alloc] init];
                if (next) MB_EVENT(listener_open);
#else
                next = mb_listener_new({implemented}, {answer});
#endif
            }}
            if (!next) status = MD_MEMORY;
        }}
        if (!status) status = MB_CALL([box->object {d['attach']}next], mc_{owner}_attach(box->object, next));
    MB_END(status = MD_EXCEPTION);
    if (status) {{
        if (next) MB_LISTENER_DROP(next);
        return status;
    }}
    /* No fallible work remains. A queued old listener stays revoked even
       when the provider reuses its slot. The new one starts muted. */
    mb_revoke_{owner}(box);
    box->listener = next;
    next->state.active = 1;
    return MD_OK;
}}""".splitlines())
