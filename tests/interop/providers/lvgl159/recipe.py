"""Reviewed operations for the private LVGL archive and generated event bridge."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import json
import shutil

from tests.interop.bindings.native_author_tests import TEXT, VALUE, binding, require
from tests.interop.bindings.native_generation_tests import put
from native_bindings import reviewed_calls
from tests.interop.providers.lvgl159.vendor import HERE, PIN, RECORD, invoke, pack, tools

# Display and descriptor references stay with the provider. Registration
# retains native context until detach and stays with its lifecycle hooks.
FORWARD = {
    "initialize": ("lv_init", None),
    "original": ("lv_display_get_screen_active", "borrow", "borrow"),
    "load": ("lv_screen_load", None, "provider"),
    "copy": ("lv_label_set_text", None, "borrow", "copy"),
    "code": ("lv_event_get_code", None, "borrow"),
    "data": ("lv_event_get_user_data", "borrow", "borrow"),
    "remove": ("lv_obj_remove_event_dsc", None, "provider", "provider"),
    "destroy": ("lv_obj_delete", None, "consume"),
    "finish": ("lv_deinit", None),
}


def calls(factory=reviewed_calls):
    spec = json.loads((RECORD / "workflows.json").read_bytes())["lv"]
    signatures = {**PIN["selected_sample"], **PIN["additional_functions"]}
    package = {symbol for group in spec["package"].values() for symbol in group}
    required = {row[0] for row in FORWARD.values()} | {
        "lv_obj_create", "lv_button_create", "lv_label_create", "lv_obj_set_size",
        "lv_obj_center", "lv_obj_add_event_cb"}
    require(package == required, "unexpected operation selection")
    plan = factory(signatures, package | set(spec["backend"]))
    for local, (symbol, lifetime, *roles) in FORWARD.items():
        inputs = plan.function(symbol)[1]
        require(len(roles) == len(inputs), f"{local}: review argument lifetimes")
        params = [(f"arg{i}", t, roles[i]) for i, t in enumerate(inputs)]
        plan.wrapper("ui_" + local, symbol, params, [arg[0] for arg in params], lifetime=lifetime)
    plan.wrapper("ui_screen", "lv_obj_create", [], [("omit",)], nullable=(0,), lifetime="owned")
    parent = [("parent", "lv_obj_t *", "receiver")]
    center = ("set", "lv_obj_center", ["child"])
    plan.construct("make_button", parent, ("lv_button_create", ["parent"]),
                   [("set", "lv_obj_set_size", ["child", 96, 48]), center], ownership="parent")
    plan.construct("make_label", parent, ("lv_label_create", ["parent"]), [center], ownership="parent")
    return plan.render()


def decisions():
    events = dict(name="Clicks", handler="receive", stop="treeStop", validate="treeCurrent",
                  identity=["slot", "generation"], fields=["code"], thread="main", posts="any",
                  delivery="queued", capacity=4, overflow="reject-new", coalesce="none",
                  failure="null-quiescent", release="stop-then-ack")
    direct = dict(treeBuild=binding(VALUE, errors="zero"),
                  treeLabel=binding(VALUE, VALUE, TEXT, errors="zero"),
                  treeTick=binding(VALUE, VALUE, VALUE, VALUE, errors="negative"),
                  treeDelete=binding(VALUE, VALUE, errors="zero"),
                  treeWrite=binding(VALUE, errors="zero"),
                  treeClickCode=binding(VALUE), treeBalanced=binding(VALUE))
    for item in direct.values():
        item["call"]["thread"] = "main"
    direct["treeWrite"]["call"]["blocking"] = "may-block"
    return dict(direct, treeStart=dict(events=events), treeStop=dict(event_for="treeStart"),
                treeCurrent=dict(event_for="treeStart"))


def prepare(p, vendor, folder):
    functions = decisions()
    direct = sorted(k for k, v in functions.items() if "call" in v)
    cc, ar = tools(p.compiler, False)
    notice = (vendor / "LICENCE.txt").read_text(encoding="utf8")
    put(p.pkg / "tree.h", (HERE / "tree.h").read_text() + "\n/*\n" + notice + "\n*/\n")
    put(p.pkg / "VERSION", "9.6.1\n")
    put(p.root / "calls.h", calls())
    p.tool("generate-support", p.root / "registry.h", "--prefix", "tree", "--slots", "3")
    invoke([*cc, "-I", p.root, "-I", vendor, "-c", HERE / "provider.c", "-o", "backend.o"], folder)
    shutil.copyfile(folder / "vendor.a", p.pkg / "tree.a")
    pack(ar, p.pkg / "tree.a", [folder / "backend.o"], folder)
    put(p.pkg / "meo.toml", '[package]\nname="widgets"\nkind="library"\n[native]\n'
        'source="bindings.h"\nheaders=["bindings.h"]\nunits=["bindings.c"]\n'
        'libraries=["tree.a"]\nlinked_symbols=' + json.dumps(direct) + "\n")
    return functions
