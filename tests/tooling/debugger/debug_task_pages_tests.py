"""Bounded page-boundary checks for parked task storage and ownership."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import os
import subprocess
import tempfile
import time

from tests.tooling.debugger.debug_engine_probe import Dap
from tests.tooling.debugger.debug_evaluate_tests import INITIALIZE
from tests.tooling.debugger.debug_tasks_tests import variables

# The parked task is cancelled by structured cleanup on exit. One explicit
# close and three managed releases must run in this order in both builds.
LEDGER = r"""
#include <stdio.h>
static uint8_t tags[] = {1, 2, 3, 4};
static int64_t order;
static size_t snapshot;
static uint8_t *makeTag(int64_t id) { return tags + id - 1; }
static void dropTag(uint8_t *tag) { order = order * 10 + *tag; }
static int64_t released(void) { return order; }
static void checkpoint(void) {
    snapshot = __atomic_load_n(&meo_main_heap.bytes, __ATOMIC_RELAXED);
}
static void verifyPause(void) {
    if (order != 2 || !snapshot ||
        snapshot != __atomic_load_n(&meo_main_heap.bytes, __ATOMIC_RELAXED)) {
        fprintf(stderr, "paused heap %zu -> %zu, release order %lld\n", snapshot,
                meo_main_heap.bytes, (long long)order);
        abort();
    }
}
static void verifyOrder(void) {
    if (meo_main_heap.bytes || meo_process_heap.bytes || order != 2143) {
        fprintf(stderr, "shutdown heap %zu, process %zu, release order %lld\n",
                meo_main_heap.bytes, meo_process_heap.bytes, (long long)order);
        abort();
    }
}
static void installLedger(void) {
    if (atexit(verifyOrder)) abort();
}
"""


SOURCE = """module pages;
import std.console { print };
extern "C" int64 released();
extern "C" void checkpoint();
extern "C" void verifyPause();
extern "C" void installLedger();
extern "C" c_owned uint8 makeTag(int64 v_id);
extern "C" void dropTag(c_inout uint8 v_tag);
alias Reader = int64 Function();
class Link { int64 v_id; Link w_next; }
class Wide { FIELDS }
class Holder {
    Reader e_reader;
    NativeResource<dropTag> e_owned;
    NativeResource<dropTag> e_child dependsOn e_owned;
    void install(int64 v_offset) {
        this?.e_reader.create(() { return v_offset; });
        unsafe {
            NativeResource s_owned = new NativeResource(makeTag(3), dropTag);
            this?.e_owned = transfer s_owned;
            NativeResource s_child = new NativeResource(makeTag(4), dropTag);
            this?.e_child = transfer s_child;
        }
    }
}
enum Color : uint8 { Red = 1, Green = 2 }
class Pair { int64 v_number; bool v_ready; constructor(int64 v_number, bool v_ready) { this.v_number = v_number; this.v_ready = v_ready; } }
class Box { Pair e_pair; constructor() { this.e_pair = new Pair(11, true); } }
class Leaf {
    int64 v_x;
    constructor(int64 v_x) { this.v_x = v_x; }
}
class Tree {
    Leaf e_leaf;
    constructor() { this.e_leaf = new Leaf(42); }
}

void parked(Receiver<string> v_rx, int64 v_depth, Leaf w_shared) {
    if (v_depth > 0) {
        parked(v_rx, v_depth - 1, w_shared);
        return;
    }
    if (v_depth == 0) { int64 v_gone = 45; }
    Tree s_tree = new Tree();
    Leaf w_old = s_tree.e_leaf;
    s_tree.e_leaf = null;
    s_tree.e_leaf = new Leaf(93);
    Leaf w_live = s_tree.e_leaf;
    Leaf w_null;
    List<embed Leaf> s_owned = new List<embed Leaf>();
    s_owned.add(new Leaf(64));
    List<weak Leaf> s_observers = new List<weak Leaf>();
    s_observers.add(w_live);
    List<embed Pair> s_pairs = new List<embed Pair>();
    s_pairs.add(new Pair(29, false));
    Pair s_pair = new Pair(12, true);
    List<int64> s_list = new List<int64>();
    int64 v_index = 0;
    while (v_index < 19) {
        s_list.add(v_index);
        v_index = v_index + 1;
    }
    string v_text = "snow " + "雪";
    string? v_maybe = "hello";
    int64? v_null = null;
    int64? v_some = -9;
    float64 v_ratio = 1.25;
    bool v_flag = true;
    Color v_color = Color.Green;
    Box s_box = new Box();
    int64 v_changed = 13;
    v_changed = 14;
    Link s_cycle = new Link();
    s_cycle.v_id = 71;
    s_cycle.w_next = s_cycle;
    Wide s_wide = new Wide();
    s_wide.v_field130 = 131;
    Map<string, embed List<embed Set<string>>> s_groups = new Map<string, embed List<embed Set<string>>>();
    s_groups.insert("team", new List<embed Set<string>>());
    s_groups["team"]?.add(new Set<string>());
    Set<string> w_tags = s_groups["team"]?.[0];
    w_tags?.add("red");
    w_tags?.add("blue");
    List<embed List<int64>> s_grid = new List<embed List<int64>>();
    s_grid.add(new List<int64>());
    s_grid[0]?.add(101);
    Map<weak Leaf, weak Leaf> s_links = new Map<weak Leaf, weak Leaf>();
    s_links.insert(w_live, w_shared);
    Set<weak Leaf> s_watch = new Set<weak Leaf>();
    s_watch.add(w_shared);
    Set<embed Leaf> s_roots = new Set<embed Leaf>();
    s_roots.add(new Leaf(65));
    Map<embed Leaf, weak Leaf> s_mixed = new Map<embed Leaf, weak Leaf>();
    s_mixed.insert(new Leaf(66), w_live);
    Map<int64, int64> s_index = new Map<int64, int64>();
    Set<int64> s_keys = new Set<int64>();
    int64 v_entry = 0;
    while (v_entry < 18) {
        s_index.insert(v_entry, v_entry + 100);
        s_keys.add(v_entry);
        v_entry = v_entry + 1;
    }
    s_index.remove(1);
    s_keys.remove(1);
    int64 v_snapshot = 28;
    Reader s_read = () { return v_snapshot; };
    v_snapshot = 33;
    Reader w_read = s_read;
    Holder s_hold = new Holder();
    s_hold.install(97);
    Reader w_expired;
    {
        Reader s_short = () { return v_snapshot + 1; };
        w_expired = s_short;
    }
    string v_big = "LONG_TEXT";
    string v_result = "";
    unsafe {
        NativeResource s_open = new NativeResource(makeTag(1), dropTag);
        NativeResource s_closed = new NativeResource(makeTag(2), dropTag);
        s_closed.close();
        ReceiveResult<string> v_delivery1 = v_rx.receive(); if (v_delivery1.status == ChannelStatus.Received) { v_result = v_delivery1.value; }
    }
}

void main() {
    unsafe { installLedger(); }
    Channel<string> s_jobs = new Channel<string>(0, 12);
    Receiver<string> v_rx = s_jobs.receiver();
    Tree s_shared = new Tree();
    Leaf w_shared = s_shared.e_leaf;
    Task<void> s_probe = async { parked(v_rx, 34, w_shared); };
    PEERS
    int64 v_attempts = 0;
    unsafe {
        while (released() != 2 && v_attempts < 12) {
            yield();
            v_attempts = v_attempts + 1;
        }
    }
    unsafe { checkpoint(); }
    int64 v_pause = 1;
    unsafe { verifyPause(); }
    print(v_pause);
    s_shared.e_leaf = null;
    s_shared.e_leaf = new Leaf(73);
    unsafe { checkpoint(); }
    int64 v_again = 2;
    unsafe { verifyPause(); }
    print(v_again);
}
""".replace("    PEERS", "".join(
    f'    Task<void> s_peer{i} = async {{ string v_out = ""; v_rx.receive(); }};\n'
    for i in range(15)))


SOURCE = SOURCE.replace("FIELDS", " ".join(f"int64 v_field{i};" for i in range(131)))
SOURCE = SOURCE.replace("LONG_TEXT", "a"*4095 + "雪" + "b"*4092 + "🌍end")


def page(dap, item):
    values = []
    seen = set()
    while item:
        ref = item["variablesReference"]
        assert ref and ref not in seen and len(seen) < 10, item
        seen.add(ref)
        items = variables(dap, item)
        item = items.pop() if items and items[-1]["name"] == "[more]" else None
        values.extend(items)
    return values


def named(dap, item):
    return {v["name"]: v for v in page(dap, item)}


def inspect_graph(dap, values, stage):
    cycle = values["s_cycle"]
    for _ in range(9):
        fields = named(dap, cycle)
        assert fields["v_id"]["value"] == "71", fields
        cycle = fields["w_next"]
    assert named(dap, cycle)["w_next"]["variablesReference"] == cycle["variablesReference"]
    wide = named(dap, values["s_wide"])
    assert len(wide) == 131 and wide["v_field130"]["value"] == "131"
    groups = named(dap, page(dap, values["s_groups"])[0])
    assert groups["key"]["value"] == '"team" [4 bytes]', groups
    tags = page(dap, groups["value"])[0]
    assert tags["meoOwnership"] == "embedded", tags
    assert [t["value"] for t in page(dap, tags)] == ['"red" [3 bytes]', '"blue" [4 bytes]']
    assert page(dap, page(dap, values["s_grid"])[0])[0]["value"] == "101"
    entries = page(dap, values["s_index"])
    assert len(entries) == 17, entries
    assert named(dap, entries[-1])["value"]["value"] == "117"
    assert [int(v["value"]) for v in page(dap, values["s_keys"])] == [0, *range(2, 18)]
    root = page(dap, values["s_roots"])[0]
    assert root["meoOwnership"] == "embedded" and named(dap, root)["v_x"]["value"] == "65"
    mixed = named(dap, page(dap, values["s_mixed"])[0])
    assert named(dap, mixed["key"])["v_x"]["value"] == "66"
    assert named(dap, mixed["value"])["v_x"]["value"] == "93"
    links = page(dap, values["s_links"])
    watch = page(dap, values["s_watch"])
    if stage:
        assert not links and not watch, (links, watch)
    else:
        pair = named(dap, links[0])
        for item, expected in ((pair["key"], "93"), (pair["value"], "42"), (watch[0], "42")):
            assert item["meoOwnership"] == "weak" and named(dap, item)["v_x"]["value"] == expected
    assert values["v_snapshot"]["value"] == "33"
    for key, role in (("s_read", "strong"), ("w_read", "weak")):
        assert values[key]["meoOwnership"] == role, values[key]
        assert named(dap, values[key])["v_snapshot"]["value"] == "28", values[key]
    assert values["w_expired"]["value"] == "<expired>", values["w_expired"]
    holder = named(dap, values["s_hold"])
    assert named(dap, holder["e_reader"])["v_offset"]["value"] == "97", holder
    resource = holder["e_owned"]
    assert "embedded" in resource["value"] and "open" in resource["value"], resource
    provider = named(dap, resource)
    dependent = named(dap, holder["e_child"])
    assert provider["parent"]["value"].startswith("#")
    assert provider["parent"]["value"] == dependent["parent"]["value"]
    assert provider["dependents"]["value"] == "1"
    assert dependent["provider"]["value"] == resource["value"].split()[1]
    first = values["v_big"]
    assert first["value"].startswith('"' + "a"*4095 + '"')
    second = page(dap, first)[0]
    assert second["name"] == "[byte 4095]" and second["value"].startswith('"雪' + "b"*4092 + '"')
    last = page(dap, second)[0]
    assert last["name"] == "[byte 8190]" and last["value"] == '"🌍end" [7 bytes]' and not last["variablesReference"]
    for key, state in (("s_open", "open"), ("s_closed", "closed")):
        item = values[key]
        assert item["meoOwnership"] == "native" and state in item["value"], item
        status = named(dap, item)
        assert set(status) == {"parent", "provider", "dependents", "view epoch"}, status
        assert status["provider"]["value"] == "none" and status["dependents"]["value"] == "0"
        assert all("0x" not in v["value"] for v in status.values())


def inspect(dap, frame, stage):
    scopes = dap.response(dap.send("scopes", {"frameId": frame}))["body"]["scopes"]
    task = next(s for s in scopes if s["name"] == "Meo tasks")
    rows = named(dap, task)
    assert len(rows) == 17 and "waiting on channel" in rows["Task #2"]["value"], rows
    running = page(dap, rows["Task #1"])[0]
    assert named(dap, running)["v_attempts"]["type"] == "int64"
    frames = page(dap, rows["Task #2"])
    assert len(frames) == 36, frames
    assert named(dap, frames[33])["v_depth"]["value"] == "33"
    values = named(dap, frames[0])
    assert "v_gone" not in values and len(values) > 16, values
    for key, expected in {
        "v_changed": "14", "v_index": "19", "v_some": "-9", "v_null": "null",
        "v_ratio": "1.25", "v_flag": "true", "v_color": "Color(2)",
        "w_old": "<expired>", "w_null": "null",
    }.items():
        assert values[key]["value"] == expected, (key, values[key])
    assert "雪" in values["v_text"]["value"] and "hello" in values["v_maybe"]["value"], values
    if stage:
        assert values["w_shared"]["value"] == "<expired>", values["w_shared"]
        assert not values["w_shared"]["variablesReference"]
    else:
        assert named(dap, values["w_shared"])["v_x"]["value"] == "42"
    assert "strong" in values["s_tree"]["value"] and "weak live" in values["w_live"]["value"], values
    leaf = named(dap, values["s_tree"])["e_leaf"]
    assert "embedded" in leaf["value"] and "parent #" in leaf["value"], leaf
    for ref in (values["w_live"], leaf):
        assert named(dap, ref)["v_x"]["value"] == "93"
    pair = named(dap, values["s_box"])["e_pair"]
    assert named(dap, pair)["v_number"]["value"] == "11"
    assert named(dap, values["s_pair"])["v_number"]["value"] == "12"
    for name, field, expected in (("s_owned", "v_x", "64"), ("s_observers", "v_x", "93"),
                                  ("s_pairs", "v_number", "29")):
        first = page(dap, values[name])[0]
        assert named(dap, first)[field]["value"] == expected, first
    elements = page(dap, values["s_list"])
    assert [int(v["value"]) for v in elements] == list(range(19)), elements
    assert not any("memoryReference" in v or "evaluateName" in v for v in values.values())
    inspect_graph(dap, values, stage)
    return leaf["variablesReference"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--lldb-dap", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    if args.lldb_dap:
        os.environ["MEO_LLDB_DAP"] = str(args.lldb_dap.resolve())
    with tempfile.TemporaryDirectory(prefix="meo-task-pages-") as directory:
        work = Path(directory)
        subprocess.run([compiler, "create", "cli", "pages"], cwd=work, check=True)
        project = work / "pages"
        source = project / "src/pages/main.meo"
        with (project / "meo.toml").open("a", encoding="utf-8") as manifest:
            manifest.write('\n[native]\nsource="ledger.h"\n')
        (project / "ledger.h").write_text(LEDGER, encoding="utf-8")
        source.write_text(SOURCE, encoding="utf-8")
        baseline = subprocess.run([compiler, "run"], cwd=project, text=True, capture_output=True)
        assert baseline.returncode == 0 and baseline.stdout.split()[-2:] == ["1", "2"], baseline
        os.environ.update(MEO_DEBUG_TASKS="1", MEO_DEBUG_RAW_C="0", MEO_DEBUG_OWNERSHIP="0")
        log = work / "adapter.log"
        dap = Dap([str(compiler), "debug", "--dap"], project, log)
        try:
            dap.response(dap.send("initialize", INITIALIZE))
            launch = dap.send("launch", {"program": str(source), "cwd": str(project)})
            dap.event("initialized", timeout=120)
            lines = [n for n, s in enumerate(SOURCE.splitlines(), 1)
                     if "int64 v_pause" in s or "int64 v_again" in s]
            points = dap.response(dap.send("setBreakpoints", {
                "source": {"path": str(source)}, "breakpoints": [{"line": n} for n in lines]
            }))["body"]["breakpoints"]
            assert len(points) == 2 and all(p["verified"] for p in points), points
            dap.response(dap.send("configurationDone", {}))
            dap.response(launch)
            old = None
            for stage, line in enumerate(lines):
                thread = dap.event("stopped")["body"]["threadId"]
                top = dap.response(dap.send("stackTrace", {"threadId": thread}))["body"]["stackFrames"][0]
                assert top["line"] == line, top
                if old:
                    assert not dap.response(dap.send("variables", {"variablesReference": old}))["success"]
                start = time.perf_counter()
                old = inspect(dap, top["id"], stage)
                print("paged task walkthrough %.2f ms" % ((time.perf_counter()-start)*1000))
                assert dap.response(dap.send("continue", {"threadId": thread}))["success"]
            assert dap.event("exited")["body"]["exitCode"] == 0
            assert dap.response(dap.send("disconnect", {}))["success"]
            assert dap.process.wait(timeout=30) == 0
        except Exception:
            print(log.read_text(errors="replace")[-1000:], str(dap.history[-2:])[-1600:])
            raise
        finally:
            dap.close()
        print("PASS 17 tasks, 36 frames, live slots, ownership, expiry, recursive and wide fields")
        print("PASS nested collections, captures, UTF-8 pages, resource order and zero live allocations")


if __name__ == "__main__":
    main()
