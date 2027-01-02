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
extern "C" c_owned uint8 makeTag(int64 idValue);
extern "C" void dropTag(c_inout uint8 tagValue);
alias Reader = int64 Function();
class Link { int64 idValue; weak Link nextView; }
class Wide { FIELDS }
class Holder {
    embed Reader readerChild;
    constructor() { this.readerChild.create(() { return 0; }); }
    embed NativeResource<dropTag> ownedChild;
    embed NativeResource<dropTag> childData dependsOn ownedChild;
    void install(int64 offsetValue) {
        this?.readerChild.create(() { return offsetValue; });
        unsafe {
            own NativeResource ownedOwner = new NativeResource(makeTag(3), dropTag);
            this?.ownedChild = transfer ownedOwner;
            own NativeResource childOwner = new NativeResource(makeTag(4), dropTag);
            this?.childData = transfer childOwner;
        }
    }
}
enum Color : uint8 { Red = 1, Green = 2 }
class Pair { int64 numberValue; bool readyValue; constructor(int64 numberValue, bool readyValue) { this.numberValue = numberValue; this.readyValue = readyValue; } }
class Box { embed Pair pair; constructor() { this.pair = new Pair(11, true); } }
class Leaf {
    int64 xValue;
    constructor(int64 xValue) { this.xValue = xValue; }
}
class Tree {
    embed Leaf leafChild;
    constructor() { this.leafChild = new Leaf(42); }
}

void parked(Receiver<string> rx, int64 depthValue, weak Leaf shared) {
    if (depthValue > 0) {
        parked(rx, depthValue - 1, shared);
        return;
    }
    if (depthValue == 0) { int64 gone = 45; }
    own Tree tree = new Tree();
    weak Leaf oldView = &tree.leafChild;
    tree.leafChild = new Leaf(93);
    weak Leaf liveView = &tree.leafChild;
    weak Leaf nullView;
    own List<embed Leaf> ownedOwner = new List<embed Leaf>();
    ownedOwner.add(new Leaf(64));
    own List<weak Leaf> observers = new List<weak Leaf>();
    observers.add(liveView);
    own List<embed Pair> pairs = new List<embed Pair>();
    pairs.add(new Pair(29, false));
    own Pair pairOwner = new Pair(12, true);
    own List<int64> listOwner = new List<int64>();
    int64 indexValue = 0;
    while (indexValue < 19) {
        listOwner.add(indexValue);
        indexValue = indexValue + 1;
    }
    string textValue2 = "snow " + "雪";
    string maybeValue = "hello";
    weak Leaf nullValue;
    int64 some = -9;
    float64 ratio = 1.25;
    bool flagValue = true;
    Color color = Color.Green;
    own Box boxOwner = new Box();
    int64 changedValue = 13;
    changedValue = 14;
    own Link cycle = new Link();
    cycle.idValue = 71;
    cycle.nextView = &cycle;
    own Wide wide = new Wide();
    wide.field130 = 131;
    own Map<string, embed List<embed Set<string>>> groupsOwner = new Map<string, embed List<embed Set<string>>>();
    groupsOwner.insert("team", new List<embed Set<string>>());
    groupsOwner["team"]?.add(new Set<string>());
    weak Set<string> tagsView = groupsOwner["team"]?.[0];
    tagsView?.add("red");
    tagsView?.add("blue");
    own List<embed List<int64>> gridOwner = new List<embed List<int64>>();
    gridOwner.add(new List<int64>());
    gridOwner[0]?.add(101);
    own Map<weak Leaf, weak Leaf> links = new Map<weak Leaf, weak Leaf>();
    links.insert(liveView, shared);
    own Set<weak Leaf> watchOwner = new Set<weak Leaf>();
    watchOwner.add(shared);
    own Set<embed Leaf> roots = new Set<embed Leaf>();
    roots.add(new Leaf(65));
    own Map<embed Leaf, weak Leaf> mixed = new Map<embed Leaf, weak Leaf>();
    mixed.insert(new Leaf(66), liveView);
    own Map<int64, int64> indexOwner = new Map<int64, int64>();
    own Set<int64> keysOwner = new Set<int64>();
    int64 entryValue = 0;
    while (entryValue < 18) {
        indexOwner.insert(entryValue, entryValue + 100);
        keysOwner.add(entryValue);
        entryValue = entryValue + 1;
    }
    indexOwner.remove(1);
    keysOwner.remove(1);
    int64 snapshotValue = 28;
    own Reader readOwner = () { return snapshotValue; };
    snapshotValue = 33;
    weak Reader readView = readOwner;
    own Holder hold = new Holder();
    hold.install(97);
    weak Reader expiredView;
    {
        own Reader shortOwner = () { return snapshotValue + 1; };
        expiredView = shortOwner;
    }
    string big = "LONG_TEXT";
    string resultValue = "";
    unsafe {
        own NativeResource open = new NativeResource(makeTag(1), dropTag);
        own NativeResource closedOwner = new NativeResource(makeTag(2), dropTag);
        closedOwner.close();
        ReceiveResult<string> delivery1 = rx.receive(); if (delivery1.status == ChannelStatus.Received) { resultValue = delivery1.value; }
    }
}

void main() {
    unsafe { installLedger(); }
    own Channel<string> jobsOwner = new Channel<string>(0, 12);
    Receiver<string> rx = jobsOwner.receiver();
    own Tree sharedOwner = new Tree();
    weak Leaf shared = &sharedOwner.leafChild;
    own Task<void> probeOwner = async { parked(rx, 34, shared); };
    PEERS
    int64 attempts = 0;
    unsafe {
        while (released() != 2 && attempts < 12) {
            yield();
            attempts = attempts + 1;
        }
    }
    unsafe { checkpoint(); }
    int64 pauseValue = 1;
    unsafe { verifyPause(); }
    print(pauseValue);
    sharedOwner.leafChild = new Leaf(73);
    unsafe { checkpoint(); }
    int64 again = 2;
    unsafe { verifyPause(); }
    print(again);
}
""".replace("    PEERS", "".join(
    f'    own Task<void> peerOwner{i} = async {{ string outValue = ""; rx.receive(); }};\n'
    for i in range(15)))


SOURCE = SOURCE.replace("FIELDS", " ".join(f"int64 field{i};" for i in range(131)))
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
    cycle = values["cycle"]
    for _ in range(9):
        fields = named(dap, cycle)
        assert fields["idValue"]["value"] == "71", fields
        cycle = fields["nextView"]
    assert named(dap, cycle)["nextView"]["variablesReference"] == cycle["variablesReference"]
    wide = named(dap, values["wide"])
    assert len(wide) == 131 and wide["field130"]["value"] == "131"
    groups = named(dap, page(dap, values["groupsOwner"])[0])
    assert groups["key"]["value"] == '"team" [4 bytes]', groups
    tags = page(dap, groups["value"])[0]
    assert tags["meoOwnership"] == "embedded", tags
    assert [t["value"] for t in page(dap, tags)] == ['"red" [3 bytes]', '"blue" [4 bytes]']
    assert page(dap, page(dap, values["gridOwner"])[0])[0]["value"] == "101"
    entries = page(dap, values["indexOwner"])
    assert len(entries) == 17, entries
    assert named(dap, entries[-1])["value"]["value"] == "117"
    assert [int(v["value"]) for v in page(dap, values["keysOwner"])] == [0, *range(2, 18)]
    root = page(dap, values["roots"])[0]
    assert root["meoOwnership"] == "embedded" and named(dap, root)["xValue"]["value"] == "65"
    mixed = named(dap, page(dap, values["mixed"])[0])
    assert named(dap, mixed["key"])["xValue"]["value"] == "66"
    assert named(dap, mixed["value"])["xValue"]["value"] == "93"
    links = page(dap, values["links"])
    watch = page(dap, values["watchOwner"])
    if stage:
        assert not links and not watch, (links, watch)
    else:
        pair = named(dap, links[0])
        for item, expected in ((pair["key"], "93"), (pair["value"], "42"), (watch[0], "42")):
            assert item["meoOwnership"] == "weak" and named(dap, item)["xValue"]["value"] == expected
    assert values["snapshotValue"]["value"] == "33"
    for key, role in (("readOwner", "strong"), ("readView", "weak")):
        assert values[key]["meoOwnership"] == role, values[key]
        assert named(dap, values[key])["snapshotValue"]["value"] == "28", values[key]
    assert values["expiredView"]["value"] == "<expired>", values["expiredView"]
    holder = named(dap, values["hold"])
    assert named(dap, holder["readerChild"])["offsetValue"]["value"] == "97", holder
    resource = holder["ownedChild"]
    assert "embedded" in resource["value"] and "open" in resource["value"], resource
    provider = named(dap, resource)
    dependent = named(dap, holder["childData"])
    assert provider["parent"]["value"].startswith("#")
    assert provider["parent"]["value"] == dependent["parent"]["value"]
    assert provider["dependents"]["value"] == "1"
    assert dependent["provider"]["value"] == resource["value"].split()[1]
    first = values["big"]
    assert first["value"].startswith('"' + "a"*4095 + '"')
    second = page(dap, first)[0]
    assert second["name"] == "[byte 4095]" and second["value"].startswith('"雪' + "b"*4092 + '"')
    last = page(dap, second)[0]
    assert last["name"] == "[byte 8190]" and last["value"] == '"🌍end" [7 bytes]' and not last["variablesReference"]
    for key, state in (("open", "open"), ("closedOwner", "closed")):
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
    assert named(dap, running)["attempts"]["type"] == "int64"
    frames = page(dap, rows["Task #2"])
    assert len(frames) == 36, frames
    assert named(dap, frames[33])["depthValue"]["value"] == "33"
    values = named(dap, frames[0])
    assert "gone" not in values and len(values) > 16, values
    for key, expected in {
        "changedValue": "14", "indexValue": "19", "some": "-9", "nullValue": "null",
        "ratio": "1.25", "flagValue": "true", "color": "Color(2)",
        "oldView": "<expired>", "nullView": "null",
    }.items():
        assert values[key]["value"] == expected, (key, values[key])
    assert "雪" in values["textValue2"]["value"] and "hello" in values["maybeValue"]["value"], values
    if stage:
        assert values["shared"]["value"] == "<expired>", values["shared"]
        assert not values["shared"]["variablesReference"]
    else:
        assert named(dap, values["shared"])["xValue"]["value"] == "42"
    assert "strong" in values["tree"]["value"] and "weak live" in values["liveView"]["value"], values
    leaf = named(dap, values["tree"])["leafChild"]
    assert "embedded" in leaf["value"] and "parent #" in leaf["value"], leaf
    for ref in (values["liveView"], leaf):
        assert named(dap, ref)["xValue"]["value"] == "93"
    pair = named(dap, values["boxOwner"])["pair"]
    assert named(dap, pair)["numberValue"]["value"] == "11"
    assert named(dap, values["pairOwner"])["numberValue"]["value"] == "12"
    for name, field, expected in (("ownedOwner", "xValue", "64"), ("observers", "xValue", "93"),
                                  ("pairs", "numberValue", "29")):
        first = page(dap, values[name])[0]
        assert named(dap, first)[field]["value"] == expected, first
    elements = page(dap, values["listOwner"])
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
                     if "int64 pauseValue" in s or "int64 again" in s]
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
