"""Reviewed class operations with native replies or copied int64 notifications."""
import re


def inspect(rows, groups):
    if not isinstance(groups, dict):
        raise ValueError("expected reviewed block methods")
    for owner, methods in groups.items():
        if not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*", owner) or not isinstance(methods, dict) or not methods:
            raise ValueError(f"{owner}: missing block operations")
        classes = [r for r in rows if r["kind"] == "ObjCInterfaceDecl"
                   and r["name"] == owner and not r["forward"]]
        if (len(classes) != 1 or classes[0]["superclass"] != "NSObject" or
                [a["kind"] for a in classes[0]["attributes"]] != ["ObjCSubclassingRestrictedAttr"]):
            raise ValueError(f"{owner}: require a sealed NSObject block provider")
        selectors = {(r["receiver"], r["name"]): r for r in rows
                     if r.get("owner") == owner and "receiver" in r}
        for name, policy in methods.items():
            row = selectors.get(("class", name))
            if not row:
                raise ValueError(f"{owner}.{name}: missing block class method")
            site = "{}:{}:{} {}".format(row["span"]["file"], *row["span"]["start"], name)
            if (not isinstance(policy, dict) or policy.get("kind") not in ("sync", "once", "repeated")
                    or row["container"] != "ObjCInterfaceDecl" or row["variadic"] or row["attributes"]
                    or len(row["parameters"]) != 1 or row["parameters"][0]["attributes"]
                    or row["parameters"][0]["type"]["spelling"] != "int (^ _Nonnull)(long)"
                    or set(row["blockers"]) - {"object method family", "unsupported ABI or ownership"}):
                raise ValueError(f"{site}: unsupported block signature or invocation policy")
            if policy["kind"] == "sync":
                if (set(policy) != {"kind", "response"} or type(policy["response"]) is not int
                        or not -(2**31) <= policy["response"] < 2**31 or row["lifetime"]["family"]
                        or row["result"]["canonical"] != "int"):
                    raise ValueError(f"{site}: synchronous block requires a native integer reply")
            else:
                stop = policy.get("cancel")
                if (set(policy) != {"kind", "cancel", "last_use"}
                        or policy["last_use"] != "final-copy-release"
                        or not isinstance(stop, str) or not re.fullmatch(r"[A-Za-z][A-Za-z0-9_]*", stop)
                        or row["lifetime"]["family"] != "new"
                        or row["result"]["spelling"] not in ("instancetype _Nullable", owner + " * _Nullable")):
                    raise ValueError(f"{site}: unverified block ownership or last use")
                cancel = selectors.get(("instance", stop))
                if (not cancel or cancel["blockers"] not in (["unsupported ABI or ownership"], ["private block disarm"])
                        or cancel["attributes"] or cancel["variadic"] or cancel["lifetime"]["family"]
                        or cancel["parameters"] or cancel["result"]["canonical"] != "void"):
                    raise ValueError(f"{site}: require synchronous nonthrowing disarm")
                cancel["blockers"] = ["private block disarm"]
            row.update(block=policy, shape="BLOCK_" + policy["kind"].upper(), blockers=[])


def contract(row, draft):
    if "block" not in row:
        return draft
    policy = row["block"]
    sync = policy["kind"] == "sync"
    c = draft["contract"]
    c.update(block=dict(policy, escapes=not sync, thread="entry" if sync else "post from any thread",
                        delivery="native constant" if sync else "owner task, four slots, no synchronous Meo",
                        start="entry, failure quiescent", stop="nonblocking, no allocation, no throw",
                        reentry=False, reply="immediate native" if sync else "queue status only"))
    c["parameters"][0].update(ownership="non-escaping" if sync else "heap copy",
                              retention="none" if sync else "provider copies through last use",
                              release="none" if sync else "release each copy")
    if not sync:
        c["result"].update(ownership="NativeCallback", retention="one provider +1", release=policy["cancel"])
    return draft


def declare(native, module):
    cls = f"Mb_{module}_CallbackSink"
    native.extend(f"""#include "blocks.h"
#ifdef __OBJC__
__attribute__((objc_subclassing_restricted))
@interface {cls} : NSObject {{
    @public MbChannel channel;
}}
@end
@implementation {cls}
- (void)dealloc {{ mb_last_use(&channel); [super dealloc]; }}
@end
typedef {cls} MbSink;
#endif""".splitlines())


def render(row, name, header, meo, native):
    d, owner, sel = row["block"], row["owner"], row["name"]
    control = "mc_" + row["suggested"][3:]
    if d["kind"] == "sync":
        proto = f"MB_API struct MbAnswer {name}(void)"
        header.append(proto + ";")
        meo.append(f'extern "C" MbAnswer {name}();')
        native.extend(f"""{proto} {{
    if (!MB_THREAD() || mb_entered) return (struct MbAnswer){{.status=MD_THREAD}};
    mb_entered = 1;
    struct MbAnswer answer = {{0}};
    MB_BEGIN
        answer.status = mb_check("{owner}", "{sel}", 0, "i24@0:8@?16");
        if (!answer.status) {{
#ifdef __OBJC__
            answer.integer = [{owner} {sel}^int(long value) {{ (void)value; return {d["response"]}; }}];
#else
            answer.integer = {control}({d["response"]});
#endif
        }}
    MB_END(answer.status = MD_EXCEPTION);
    mb_entered = 0;
    return answer;
}}""".splitlines())
        return
    proto = f"MB_API void *{name}(int (*post)(void *, int64_t), void *context, void (*done)(void *))"
    stop = f"MB_API void {name}_stop(void *handle)"
    header.extend([proto + ";", stop + ";"])
    meo.extend([f'extern "C" NativePtr {name}(c_callback_int64 postValue, NativePtr contextValue, c_callback_done done);',
                f'extern "C" void {name}_stop(NativePtr handleValue);'])
    mode = "MB_ONCE" if d["kind"] == "once" else "MB_MANY"
    native.extend(f"""{proto} {{
    if (!MB_THREAD() || mb_entered || !post || !context || !done || MB_FAIL(capture)) return NULL;
    mb_entered = 1;
    MbSink *sink = NULL;
    {owner} *provider = NULL;
#ifdef __OBJC__
    int (^copy)(long) = NULL;
#else
    MbSink *copy = NULL;
#endif
    MB_BEGIN
        if (!mb_check("{owner}", "{sel}", 0, "@24@0:8@?16") &&
            !mb_check("{owner}", "{d["cancel"]}", 1, "v16@0:8")) {{
            sink = MB_CALL([MbSink new], mb_new_sink());
        }}
        if (sink) {{
            MB_EVENT(capture_open);
            MbChannel *ch = MB_STATE(sink);
            ch->post = post;
            ch->done = done;
            ch->context = context;
            atomic_init(&ch->state, {mode});
            if (!MB_FAIL(copy)) {{
#ifdef __OBJC__
                copy = Block_copy(^int(long value) {{ return mb_deliver(MB_STATE(sink), value); }});
#else
                copy = mb_keep_sink(sink);
#endif
            }}
            if (copy) {{
                MB_EVENT(copy);
                provider = MB_CALL([{owner} {sel}copy], {control}(copy));
            }}
        }}
    MB_END(provider = NULL);
    if (copy) {{
#ifdef __OBJC__
        Block_release(copy);
#else
        MB_DROP_SINK(copy);
#endif
        MB_EVENT(drop);
    }}
    if (provider && !MB_INSTANCE(provider, {owner})) {{
        MB_RELEASE(provider);
        provider = NULL;
    }}
    if (!provider && sink) {{ MB_DROP_SINK(sink); sink = NULL; }}
    if (sink) {{
        MB_STATE(sink)->provider = provider;
        MB_STATE(sink)->armed = 1;
        MB_EVENT(start);
    }}
    mb_entered = 0;
    return sink;
}}
{stop} {{
    /* NativeCallback is pinned and nontransferable. Never silently lose
       the only handle on a violation of the private stop contract. */
    if (!MB_THREAD() || mb_entered || !handle) abort();
    mb_entered = 1;
    MbSink *sink = handle;
    MbChannel *ch = MB_STATE(sink);
    atomic_store(&ch->state, MB_CLOSED);
    {owner} *provider = ch->provider;
    ch->provider = NULL;
    MB_EVENT(stop);
    MB_CALL([provider {d["cancel"]}], mc_{owner}_{d["cancel"]}(provider));
    MB_RELEASE(provider);
    MB_DROP_SINK(sink);
    mb_entered = 0;
}}""".splitlines())
