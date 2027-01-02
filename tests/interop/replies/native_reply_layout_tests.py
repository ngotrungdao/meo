"""Check target frame data and the exact 20 KiB ordered record boundary."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import subprocess
from types import SimpleNamespace
import tempfile

from tests.interop.replies.native_advanced_reply_tests import stack_usage
from tests.interop.bindings.native_author_tests import require
from tests.interop.providers.native_call_plan_tests import compile_probe
from tests.interop.bindings.native_generation_tests import put, run, published
from tests.interop.providers.native_types_tests import invoke


HEADER = """#pragma once
#include <stdint.h>
struct Block { uint8_t data[4096]; };
struct Pair { struct Block first, second; };
int64_t packets(int (*)(uint64_t, struct Pair, struct Pair, struct Block *), uint64_t);
"""
UNIT = """#include "packet.h"
#include <string.h>
/* Explicit adapter for a larger, aligned native record. The policy needs
   only its first and last pair. Publish one block after the callback. */
struct Large { uint64_t revision; struct Pair pairs[3]; };
typedef int (*Policy)(uint64_t, struct Pair, struct Pair, struct Block *);
static int deliver(const void *raw, size_t n, struct Block *out, size_t capacity,
                   Policy fn, uint64_t ticket) {
    if (!raw || !out || n < sizeof(struct Large) || capacity < sizeof(*out) ||
        (uintptr_t)raw % _Alignof(struct Large) != 0 ||
        n > UINTPTR_MAX - (uintptr_t)raw || capacity > UINTPTR_MAX - (uintptr_t)out)
        return 0;
    const struct Large *src = raw;
    struct Block pending = {0};
    if (fn(ticket, src->pairs[0], src->pairs[2], &pending)) return 0;
    memcpy(out, &pending, sizeof(pending));
    return 1;
}
int64_t packets(Policy fn, uint64_t ticket) {
    struct Large data = {0};
    data.pairs[0].first.data[4095] = 7;
    data.pairs[2].second.data[0] = 42;
    struct Block *dst = &data.pairs[0].first;
    const unsigned char *misaligned = (const unsigned char *)&data + 1;
    if (deliver(NULL, sizeof(data), dst, sizeof(*dst), fn, ticket) ||
        deliver(&data, sizeof(data)-1, dst, sizeof(*dst), fn, ticket) ||
        deliver(misaligned, sizeof(data), dst, sizeof(*dst), fn, ticket) ||
        deliver(&data, SIZE_MAX, dst, sizeof(*dst), fn, ticket) ||
        deliver(&data, sizeof(data), dst, sizeof(*dst)-1, fn, ticket) ||
        dst->data[0] != 0 || dst->data[4095] != 7) return 0;
    if (!deliver(&data, sizeof(data), dst, sizeof(*dst), fn, ticket)) return 0;
    return dst->data[0] == 42 && dst->data[4095] == 7 ? 42 : 0;
}
"""
SOURCE = """module packets;
import std.console { print };
extern "C" struct Part as "struct Block" {
    uint8[4096] dataValue as "data";
}
extern "C" struct Packet as "struct Pair" {
    Part firstValue as "first";
    Part secondValue as "second";
}
extern "C" int64 packets(c_reply<(Packet, Packet), Part> cb);
Part edit(Packet aValue, Packet bValue) {
    Part outValue = aValue.firstValue;
    outValue.dataValue[0] = bValue.secondValue.dataValue[0];
    return outValue;
}
void main() { unsafe { print(packets(edit)); } }
"""


# Sample the deepest actual nested entry from the provider. This includes
# its adapter and the probe overhead. It is not a sum of unrelated maxima.
FRAMES = r"""
static _Thread_local uintptr_t base, span;
__attribute__((no_instrument_function))
void __cyg_profile_func_enter(void *fn, void *from) {
    (void)from;
    uintptr_t here = (uintptr_t)__builtin_frame_address(0);
    if (fn == (void *)packets) base = here;
    if (base && here < base && base - here > span) span = base - here;
}
__attribute__((no_instrument_function))
void __cyg_profile_func_exit(void *fn, void *from) {
    (void)from;
    if (fn == (void *)packets) {
        base = 0;
        fprintf(stderr, "span %llu\n", (unsigned long long)span);
    }
}
"""


def verify(compiler, root):
    run(compiler, "create", "cli", "packets", cwd=root)
    app = root / "packets"
    source = app / "src/packets/main.meo"
    header = app / "packet.h"
    with (app / "meo.toml").open("a") as f:
        f.write('\n[native]\nsource="private.h"\nheaders=["packet.h"]\nunits=["packet.c"]\n')
    put(app / "private.h", "/* Separate unit. */\n")
    put(header, HEADER)
    put(app / "packet.c", UNIT)
    put(source, SOURCE)
    run(compiler, "check", cwd=app)
    run(compiler, "build", cwd=app)
    require(run(compiler, "run", cwd=app) == "42", "release failed")
    run(compiler, "build", "--debug", cwd=app)
    require(run(app / "build/debug" / ("packets" + compiler.suffix), cwd=app) == "42", "debug failed")
    before = published(app)
    put(root / "raw.meo", SOURCE.split("\n", 1)[1])
    run(compiler, "--emit-c", "--c-header", header, root / "raw.meo", root / "program.c", cwd=root)
    stack = stack_usage(compiler, root)
    probe = SimpleNamespace(compiler=compiler, root=root)
    put(root / "measure.c", '#include "program.c"\n' + UNIT + FRAMES)
    for mode, frames in stack.items():
        exe, env = compile_probe(probe, "measure" + mode, root / "measure.c", app, False,
                                 "-" + mode, "-finstrument-functions", "-fno-omit-frame-pointer")
        trace = subprocess.run([exe], env=env, cwd=root, text=True, capture_output=True, timeout=25)
        require(trace.returncode == 0 and trace.stdout.strip() == "42" and
                trace.stderr.startswith("span "), trace)
        frames["nested_span"] = int(trace.stderr.split()[1])
        require(frames["nested_span"] >= 20480, frames)
        print(mode, frames, flush=True)
    # Same overall record size. A different field extent is still a mismatch.
    put(header, HEADER.replace("data[4096]", "data[4095]; uint8_t extra"))
    failed = invoke(compiler, app, "build")
    require(failed.returncode and "main.meo:4" in failed.stderr and
            published(app) == before, failed)
    # All individual layouts and the header signature match. Only the
    # aggregate size is invalid. The fixture body need not link.
    put(header, HEADER.replace("struct Block *", "struct Pair *"))
    put(source, SOURCE.replace("), Part>", "), Packet>").replace("Part edit", "Packet edit")
        .replace("return outValue;", "return aValue;"))
    failed = invoke(compiler, app, "build")
    require(failed.returncode and "20480" in failed.stderr and
            "main.meo:10" in failed.stderr and published(app) == before, failed)
    put(header, HEADER)
    put(source, SOURCE)
    require(run(compiler, "run", cwd=app) == "42", "recovery")
    print("PASS 4096, nested 8192, 20480 total, changed extent, aggregate rejection and recovery")
    return stack


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="reply layout ") as folder:
        data = verify(args.compiler.resolve(strict=True), Path(folder).resolve())
        if args.report:
            put(args.report, json.dumps(data, indent=2, sort_keys=True) + "\n")
