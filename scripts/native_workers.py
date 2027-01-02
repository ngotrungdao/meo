"""Lower an explicitly reviewed deferred provider to V1 scoped library workers."""
from pathlib import Path

from native_contracts import fields, require
from native_events import prototype, record_pointer
from native_resources import identifier
from native_types import IDENT


ROLES = ("submit", "step", "cancel", "drain", "retire")


def adapter(surface, contracts, symbol):
    spec = contracts[symbol]["worker"]
    fields(spec, (*ROLES, "limit", "alignment", "steps", "workers", "final_access"))
    require(spec["final_access"] == "drain-return", "drain must guarantee final access on return")
    for key in ("limit", "steps", "alignment"):
        require(type(spec[key]) is int and 0 < spec[key] <= 0x7fffffff,
                f"expected a positive bounded {key}")
    require(not spec["alignment"] & (spec["alignment"] - 1), "alignment must be a power of two")
    hooks = {"reserve": symbol, **{k: spec[k] for k in ROLES}}
    require(all(isinstance(v, str) and IDENT.fullmatch(v) for v in hooks.values()) and
            len(set(hooks.values())) == len(hooks), "expected six distinct provider hooks")
    # Keep the provider protocol closed. Every selected function is pinned
    # and checked against the installed header, including the output depth.
    id_arg = ["uint64_t"]
    signatures = dict(reserve=("uint64_t", ["int64_t", "uint8_t **"]),
                      submit=("int", ["uint64_t", "int64_t", "int"]),
                      step=("int", ["uint64_t", "uint64_t *", "int64_t *"]),
                      cancel=("void", id_arg), drain=("void", id_arg), retire=("void", id_arg))
    tag = None
    for role, name in hooks.items():
        if role != "reserve":
            require(contracts.get(name, {}).get("worker_for") == symbol,
                    f"{role} requires a matching worker_for decision")
        fn = surface["api"].get(name, {})
        args = fn.get("parameters")
        require(args and name not in surface["macros"] and prototype(fn), f"{role} requires a fixed C prototype")
        current = record_pointer(args[0], const=True)
        tag = tag or current
        result, expected = signatures[role]
        require(tag == current and fn["result"]["spelling"] == result
                and [p["spelling"] for p in args[1:]] == expected,
                f"{role} has the wrong handle or signature")
    workers = spec["workers"]
    require(isinstance(workers, dict) and 1 <= len(workers) <= 4 and
            all(identifier(n) for n in workers), "expected named private workers")
    template = Path(__file__).with_name("native_worker.c.in").read_text(encoding="utf8")
    exports, declarations, headers, unit = {}, [], [], ["#include <string.h>"]
    for name, direction in sorted(workers.items()):
        directions = ("in", "out", "inout", "native")
        require(direction in directions, "unknown worker direction")
        external = exports[name] = "meo_worker_" + name
        proto = f"int64_t {external}(uint8_t *data, int64_t length, const {tag} *owner, void *context)"
        headers.append(proto + ";")
        declarations.append(f'extern "C" int64 {name}(c_inout uint8 bytesValue, int64 lengthValue, '
                            f'c_in Bound_{tag[7:]} ownerValue, NativePtr contextValue) as "{external}";')
        values = dict(hooks, prototype=proto, limit=spec["limit"], align=spec["alignment"],
                      steps=spec["steps"], direction=directions.index(direction) + 1,
                      read=int(direction in ("in", "inout")), write=int(direction in ("out", "inout")),
                      clear=int(direction == "out"), native=int(direction == "native"))
        code = template
        for key, value in values.items():
            code = code.replace("@" + key.upper() + "@", str(value))
        unit.extend(code.splitlines())
    first = next(iter(exports))
    return dict(outcome="generated adapter", local=first, external=exports[first], tags=[tag],
                exports=exports, declaration=declarations[0], additional=declarations[1:],
                prototype=headers[0], headers=headers[1:], unit=unit)
