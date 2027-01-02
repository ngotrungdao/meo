"""Phase 19 controls for ordinary iteration and ordered native callbacks."""
from pathlib import Path
import sys

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import re
import subprocess
import tempfile
from types import SimpleNamespace

from tests.interop.replies.native_advanced_reply_tests import contracts, rejected
from tests.interop.bindings.native_author_tests import require
from tests.interop.providers.native_call_plan_tests import compile_probe, sweep_program
from tests.interop.bindings.native_generation_tests import Project, put, run


SUM = """module practical;
import std.console { print };
int64 total(weak List<int64> values) {
    int64 sumValue = 0;
    for (int64 itemValue in values) {
        sumValue = sumValue + itemValue;
    }
    return sumValue;
}
"""
PHASE18 = SUM + """void main() {
    own List<int64> valuesOwner = new List<int64>();
    valuesOwner.add(40);
    valuesOwner.add(2);
    print(total(valuesOwner));
}
"""
ORDINARY = PHASE18.replace("print(total(valuesOwner));",
                           "weak List<int64> values = &valuesOwner; print(total(values));")
ORDERED = SUM + """extern "C" int64 reduce(c_reply<(copy List<int64>), int64> policyValue);
void main() { unsafe { print(reduce(total)); } }
"""
HEADER = """#include <stdint.h>
int64_t reduce(int (*reply)(uint64_t, const int64_t *, uint64_t, int64_t *), uint64_t ticket) {
    int64_t values[] = {40, 2}, answer = -1;
    int64_t expected = values[0] + values[1];
    return !reply(ticket, values, 2, &answer) && answer == expected ? answer : -1;
}
"""


FRAME = """module frame;
import std.console { print };
extern "C" int64 inspect(const nativebuffer dataValue, int64 lengthValue);
extern "C" int64 fetch(c_reply<(copy List<uint8>), int64> limits(65536, 65536) replyValue);
int64 sample(weak List<uint8> bytesView) {
    if ((bytesView?.count() ?? 0) == 0) { return 0; }
    if (bytesView?.[0] == 42) { return 42; }
    return -1;
}
void main() {
    own NativeBuffer bytesOwner = new NativeBuffer(16);
    own NativeView windowOwner = new NativeView(bytesOwner, 0, 16);
    windowOwner[0] = 42;
    unsafe {
        if (inspect(bytesOwner, 16) != 42) { print(-1); return; }
        print(fetch(sample));
    }
}
"""
FRAME_HEADER = """#pragma once
#include <stdint.h>
int64_t inspect(const void *, int64_t);
int64_t fetch(int (*)(uint64_t, const uint8_t *, uint64_t, int64_t *), uint64_t);
"""
PROVIDER = """#include "frame.h"
static int opened, closed;
static uint8_t pixels[65536] = {42};
int64_t inspect(const void *p, int64_t length) {
    return length == 16 ? *(const uint8_t *)p : -1;
}
int64_t fetch(int (*reply)(uint64_t, const uint8_t *, uint64_t, int64_t *), uint64_t ticket) {
    int64_t answer = -7;
    ++opened;
    int status = reply(ticket, pixels, sizeof pixels, &answer);
    ++closed;
    return status ? -1 : answer;
}
"""
# Keep instrumentation in the independent allocation probe. No timing
# or ownership checks are compiled into shipped programs.
ACCOUNT = r"""
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdint.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#endif
#define UNTRACKED __attribute__((no_instrument_function))
static UNTRACKED uint64_t now_ns(void) {
#ifdef _WIN32
    LARGE_INTEGER tick, freq;
    QueryPerformanceCounter(&tick);
    QueryPerformanceFrequency(&freq);
    return (uint64_t)((double)tick.QuadPart * 1e9 / freq.QuadPart);
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ULL + t.tv_nsec;
#endif
}
static uintptr_t base, peak_stack;
UNTRACKED void __cyg_profile_func_enter(void *fn, void *site) {
    uintptr_t sp = (uintptr_t)&fn;
    if (base && base > sp && base - sp > peak_stack) peak_stack = base - sp;
}
UNTRACKED void __cyg_profile_func_exit(void *fn, void *site) {}
static uint64_t elapsed, direct;
#include <stdint.h>
#define MEO_ALLOCATION_PROBE_ENTRY run_program
#include "allocation_probe.c"
#include "frame.c"

static void balance(void) {
    if (opened != closed || live_count || meo_reply_current) abort();
    fprintf(stderr, "stack %llu dispatch_ns %llu direct_ns %llu\n",
            (unsigned long long)peak_stack, (unsigned long long)elapsed, (unsigned long long)direct);
    fprintf(stderr, "owners %d releases %d pending 0\n", opened, closed);
}
int main(int argc, char **argv) {
    if (atexit(balance)) return 91;
    return run_program(argc, argv);
}
"""


BORROW = FRAME.replace("copy List<uint8>), int64> limits(65536, 65536)", "borrow bytes), int64>").replace(
    "List<uint8> bytesView", "const NativeView bytesViewView").replace(
    "(bytesView?.count() ?? 0)", "bytesViewView.count()").replace("bytesView?.[", "bytesViewView[")


def measured(compiler, root, app, provider, statement, reference):
    instrument = """base = (uintptr_t)&answer;
    uint64_t start = now_ns();
    %s
    direct = now_ns() - start;
    start = now_ns();
    %s
    elapsed = now_ns() - start;
    base = 0;""" % (reference, statement)
    require(statement in provider, statement)
    put(root / "frame.c", provider.replace(statement, instrument))
    return sweep_program(SimpleNamespace(root=root, compiler=compiler), app, args.sanitize, root, "42",
                         "-finstrument-functions")


def frame_probe(compiler, root, app, size):
    return measured(compiler, root, app, PROVIDER.replace("sizeof pixels", str(size)),
                    f"int status = reply(ticket, pixels, {size}, &answer);",
                    "volatile int64_t expected = pixels[0]; if (expected != 42) abort();")


def boundaries(compiler, app):
    src = app / "src/frame/main.meo"
    # Each malformed input ends a fresh provider call. Never dereference
    # the intentionally impossible lengths in the provider.
    code = BORROW.replace("bytesViewView[0] == 42", "bytesViewView[bytesViewView.count() - 1] == 42")
    code = code.replace("return -1;", "return bytesViewView[bytesViewView.count()];")
    code = code.replace("print(fetch(sample));", "print(fetch(sample) + " + " + ".join(["fetch(sample)"] * 5) + ");")
    provider = PROVIDER.replace("    int status = reply(ticket, pixels, sizeof pixels, &answer);", """
    static unsigned step;
    unsigned i = step++;
    int status;
    if (i == 0) {
        if (!reply(ticket + 1, pixels, 1, &answer) || answer != -7) return -100;
        status = reply(ticket, pixels, 1, &answer);
    } else if (i == 1) status = reply(ticket, 0, 0, &answer);
    else if (i == 2) status = reply(ticket, 0, 1, &answer);
    else if (i == 3) status = reply(ticket, pixels, UINT64_MAX, &answer);
    else if (i == 4) status = reply(ticket, (const uint8_t *)&answer, 1, &answer);
    else status = reply(ticket, pixels, sizeof pixels, &answer);
    if (i >= 2) return status && answer == -7 ? 0 : -100;
    """)
    put(src, code)
    put(app / "frame.c", provider)
    require(run(compiler, "run", cwd=app) == "42", "byte range validation")
    rejected(compiler, app, src, BORROW.replace("return -1;", "bytesViewView[0] = 1; return -1;"), "read-only")
    put(src, BORROW)
    put(app / "frame.c", PROVIDER)


def generated(compiler, root):
    code = BORROW[BORROW.index("int64 sample"):BORROW.index("void main")]
    author = Project(compiler, root / "author", "frame", "frame.h", "frame.c",
                     "module frame;\n" + code + "public int64 verify(){ unsafe { return fetch(sample); } }\n")
    put(author.pkg / "frame.h", FRAME_HEADER)
    put(author.pkg / "frame.c", PROVIDER)
    put(author.pkg / "VERSION", "1\n")
    manifest = author.pkg / "meo.toml"
    put(manifest, manifest.read_text().replace('headers=["bindings.h"]', 'headers=["frame.h","bindings.h"]'))
    spec = contracts()["lines"]["reply"]
    del spec["text"], spec["snapshots"]
    spec.update(inputs=["borrow bytes"], provider=[], borrow=dict(access="read", unit="bytes", stable=True,
                retain=False, release="after-dispatch"))
    functions = dict(fetch=dict(reply=spec))
    author.inspect(functions)
    author.review(functions)
    image, _ = author.generate()
    _, lines = author.consumer(image)
    require(lines == ["42"], lines)
    old = author.approved.read_bytes()
    for change in (dict(stable=False), dict(retain=True), dict(release="before-dispatch")):
        author.review(dict(fetch=dict(reply=dict(spec, borrow=dict(spec["borrow"], **change)))), error="borrow")
        require(old == author.approved.read_bytes(), "approval changed")


def frames(compiler, root):
    run(compiler, "create", "cli", "frame", cwd=root)
    app = root / "frame"
    with (app / "meo.toml").open("a") as manifest:
        manifest.write('\n[native]\nsource="bridge.h"\nheaders=["frame.h"]\nunits=["frame.c"]\n')
    put(app / "bridge.h", "/* independent provider */\n")
    put(app / "frame.h", FRAME_HEADER)
    put(app / "frame.c", PROVIDER)
    put(app / "src/frame/main.meo", FRAME)
    run(compiler, "build", cwd=app)
    require(run(compiler, "run", cwd=app) == "42", "outbound and incoming frame")
    put(root / "account.c", ACCOUNT)
    put(root / "raw.meo", FRAME.split("\n", 1)[1])
    run(compiler, "--emit-c", "--c-header", app / "frame.h", root / "raw.meo", root / "program.c", cwd=root)
    counts = frame_probe(compiler, root, app, 65536)
    if not args.baseline:
        print("PASS copied 16", frame_probe(compiler, root, app, 16))
    print("PASS copied 65536 bytes", json.dumps(counts), flush=True)
    if args.baseline:
        return
    put(app / "src/frame/main.meo", BORROW)
    run(compiler, "build", cwd=app)
    require(run(compiler, "run", cwd=app) == "42", "borrow")
    put(root / "raw.meo", BORROW.split("\n", 1)[1])
    run(compiler, "--emit-c", "--c-header", app / "frame.h", root / "raw.meo", root / "program.c", cwd=root)
    data = frame_probe(compiler, root, app, 65536)
    small = frame_probe(compiler, root, app, 16)
    print("PASS borrowed 16", small)
    require(small["peak"] == data["peak"], data)
    require(data["peak"] < 65536 and data["attempts"] < counts["attempts"], data)
    require("const MeoReplyBytes view = {in->a0, in->n0, call->ticket}" in
            (root / "program.c").read_text(), "borrowed descriptor must point at provider storage")
    print("PASS borrowed", data, flush=True)
    boundaries(compiler, app)


def loop_edges(compiler, app, src):
    # One dispatch per provider call so rejection never poisons a sibling.
    header = HEADER[:HEADER.index("    int64_t values")] + """
    static unsigned step;
    static int64_t values[1025] = {40, 2};
    static const unsigned sizes[] = {0, 1, 1024, 1025};
    unsigned i = step++;
    int64_t answer = -7;
    int status = reply(ticket, values, sizes[i], &answer);
    if (i == 3) return status && answer == -7 ? 0 : -100;
    return status ? -100 : answer;
}
"""
    put(app / "provider.h", header)
    put(src, ORDERED.replace("print(reduce(total));",
        "print(reduce(total) + reduce(total) + reduce(total) + reduce(total) - 40);"))
    require(run(compiler, "run", cwd=app) == "42", "snapshot count boundaries")
    put(app / "provider.h", HEADER.replace("    return !reply(ticket, values, 2, &answer) && answer == expected ? answer : -1;",
        "    if (!reply(ticket, values, 2, &answer) || answer != -1) abort(); return -1;").replace(
        "#include <stdint.h>", "#include <stdint.h>\n#include <stdlib.h>"))
    put(src, ORDERED.replace("int64 total", "exception Stop {}\nint64 total").replace(
        "sumValue = sumValue + itemValue;", "sumValue = sumValue + itemValue; if (sumValue == 42) { throw Stop(); }").replace(
        "print(reduce(total));", "try { print(reduce(total)); } catch (Stop stopValue) { print(42); }"))
    require(run(compiler, "run", cwd=app) == "42", "late throw rollback")
    put(app / "provider.h", HEADER)


def cancellation(compiler, root):
    fixture = TESTS / "interop/replies/reply19"
    source = """import std.console { print };
extern "C" int64 dispatchBytes(int64 modeValue, c_reply<(SLOT), int64> handlerValue);
extern "C" int64 finished();
HANDLER
void main() {
    unsafe {
        if (dispatchBytes(0, sample) != 42 || dispatchBytes(1, sample) != 42) { return; }
        {
            own Task<void> childOwner = async { unsafe { dispatchBytes(2, sample); } };
            yield();
        }
        yield();
        print(finished());
    }
}
"""
    for slot, handler in [
            ("borrow bytes", "int64 sample(const weak NativeView bytesView) { return bytesView[0]; }"),
            ("copy List<uint8>", "int64 sample(weak List<uint8> dataView) { for (uint8 byteValue in dataView) { "
                                 "if (byteValue == 42) { return 42; } } return -1; }")]:
        put(root / "stop.meo", source.replace("SLOT", slot).replace("HANDLER", handler))
        output = root / "program.c"
        run(compiler, "--emit-c", "--c-header", fixture / "stop.h", root / "stop.meo", output, cwd=root)
        dispatch, = set(re.findall(r"meo_reply_dispatch_ordered_\d+", output.read_text()))
        exe, env = compile_probe(SimpleNamespace(root=root, compiler=compiler), "stop", fixture / "stop.c",
                                 fixture, args.sanitize, "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES",
                                 "-DMEO_COUNT_ATTEMPTS", "-DISOLATE_PROBE", "-DMEO_WORKERS=1",
                                 "-finstrument-functions", "-DDISPATCH=" + dispatch)
        result = subprocess.run([exe, "count"], env=env, cwd=root, text=True, capture_output=True, timeout=25)
        require(result.returncode == 0 and result.stdout.strip() == "42" and "final 0" in result.stderr
                and "Sanitizer" not in result.stderr, result)
        print("PASS stopped dispatch and staged edit rollback", slot, flush=True)


def verify(compiler, root):
    if not args.baseline:
        cancellation(compiler, root)
    frames(compiler, root)
    if not args.baseline:
        generated(compiler, root)
    run(compiler, "create", "cli", "practical", cwd=root)
    app = root / "practical"
    src = app / "src/practical/main.meo"
    with (app / "meo.toml").open("a") as manifest:
        manifest.write('\n[native]\nsource="provider.h"\n')
    put(app / "provider.h", HEADER)
    put(src, PHASE18 if args.baseline else ORDINARY)
    run(compiler, "build", cwd=app)
    require(run(compiler, "run", cwd=app) == "42", "ordinary iteration")
    if not args.baseline:
        run(compiler, "build", "--debug", cwd=app)
        rejected(compiler, app, src, PHASE18, "strong argument")
        run(compiler, "build", "--debug", cwd=app, error="strong argument")
        run(compiler, "run", cwd=app, error="strong argument")
        put(src, ORDERED)
        run(compiler, "build", cwd=app)
        require(run(compiler, "run", cwd=app) == "42", "ordered reduction")
        put(root / "raw.meo", ORDERED.split("\n", 1)[1])
        put(root / "reduce.h", "#include <stdint.h>\nint64_t reduce(int (*)(uint64_t,const int64_t *,uint64_t,int64_t *),uint64_t);\n")
        run(compiler, "--emit-c", "--c-header", root / "reduce.h", root / "raw.meo", root / "program.c", cwd=root)
        provider = "static int opened, closed;\n" + HEADER.replace(
            "int64_t expected = values[0] + values[1];", "++opened;").replace(
            "return !reply(ticket, values, 2, &answer) && answer == expected",
            "int status = reply(ticket, values, 2, &answer); ++closed; return !status && answer == expected")
        print("PASS loop", measured(compiler, root, app, provider, "int status = reply(ticket, values, 2, &answer);",
                                    "volatile int64_t expected = 0; for (int i=0;i<2;i++) expected += values[i];"))
        loop_edges(compiler, app, src)
        flow = ORDERED.replace("for (", "items: for (").replace("sumValue = sumValue + itemValue;", """
            if (itemValue == 40) { continue items; }
            sumValue = itemValue;
            break items;
        """).replace("return sumValue;", """
            for (int64 firstValue in values) { return sumValue + firstValue; }
            return -1;
        """)
        put(src, flow)
        require(run(compiler, "run", cwd=app) == "42", "label and early return")
        run(compiler, "build", "--debug", cwd=app)
        require(run(app / "build/debug" / ("practical" + compiler.suffix), cwd=app) == "42", "debug")
        rejected(compiler, app, src, ORDERED.replace("sumValue = sumValue", "values?.add(1); sumValue = sumValue"), "forbids")
        rejected(compiler, app, src, ORDERED.replace("sumValue = sumValue", "while (true) {} sumValue = sumValue"), "forbids")
        rejected(compiler, app, src, ORDERED.replace("sumValue = sumValue", "for (int64 nValue in values) {} sumValue = sumValue"), "top-level scalar")
        disguised = ORDERED.replace("extern", "int64 proxy(weak List<int64> arg) { return total(arg); }\nextern").replace(
            "reduce(total)", "reduce(proxy)")
        rejected(compiler, app, src, disguised, "top-level scalar")
        put(src, ORDERED)
        require(run(compiler, "run", cwd=app) == "42", "repair")
        print("PASS labeled exits, rollback, limits, helper and mutation rejection")
        return
    diagnostic = rejected(compiler, app, src, ORDERED, "forbids waits, loops")
    print("PASS ordinary sum 42, ordered check/build/LSP rejection", diagnostic)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--baseline", action="store_true",
                        help="run against the Phase 18 compiler")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="practical replies ") as folder:
        verify(args.compiler.resolve(strict=True), Path(folder).resolve())
