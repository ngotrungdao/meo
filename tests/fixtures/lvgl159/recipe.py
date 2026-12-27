"""Reviewed operations for the private LVGL archive and generated event bridge."""
import json
import shutil

from native_author_tests import TEXT, VALUE, binding, require
from native_generation_tests import put
from vendor import HERE, PIN, RECORD, invoke, pack, tools

# Project only reviewed arguments. No vendor object, descriptor or event escapes to Meo.
OPERATIONS = {
    "initialize": ("lv_init", "void", ""),
    "original": ("lv_display_get_screen_active", "lv_obj_t *", "lv_display_t *display", "display"),
    "screen": ("lv_obj_create", "lv_obj_t *", "", "NULL"),
    "load": ("lv_screen_load", "void", "lv_obj_t *obj", "obj"),
    "button": ("lv_button_create", "lv_obj_t *", "lv_obj_t *parent", "parent"),
    "size": ("lv_obj_set_size", "void", "lv_obj_t *obj", "obj", "96", "48"),
    "center": ("lv_obj_center", "void", "lv_obj_t *obj", "obj"),
    "label": ("lv_label_create", "lv_obj_t *", "lv_obj_t *parent", "parent"),
    "copy": ("lv_label_set_text", "void", "lv_obj_t *label, const char *text", "label", "text"),
    "listen": ("lv_obj_add_event_cb", "lv_event_dsc_t *",
               "lv_obj_t *obj, lv_event_cb_t fn, lv_event_code_t code, void *data", "obj", "fn", "code", "data"),
    "code": ("lv_event_get_code", "lv_event_code_t", "lv_event_t *event", "event"),
    "data": ("lv_event_get_user_data", "void *", "lv_event_t *event", "event"),
    "remove": ("lv_obj_remove_event_dsc", "bool", "lv_obj_t *obj, lv_event_dsc_t *dsc", "obj", "dsc"),
    "destroy": ("lv_obj_delete", "void", "lv_obj_t *obj", "obj"),
    "finish": ("lv_deinit", "void", ""),
}


def calls():
    spec = json.loads((RECORD / "workflows.json").read_bytes())["lv"]
    signatures = {**PIN["selected_sample"], **PIN["additional_functions"]}
    package = {symbol for group in spec["package"].values() for symbol in group}
    require(package == {row[0] for row in OPERATIONS.values()}, "unexpected operation selection")
    lines = [f'_Static_assert(__builtin_types_compatible_p(__typeof__({name}), {signatures[name]}),'
             f' "review {name}");' for name in sorted(package | set(spec["backend"]))]
    for local, (symbol, result, params, *args) in OPERATIONS.items():
        prefix = "" if result == "void" else "return "
        lines.extend([f"static {result} ui_{local}({params or 'void'}) {{",
                      f"    {prefix}{symbol}({', '.join(args)});", "}"])
    for widget, actions in (("button", ("size", "center")), ("label", ("center",))):
        lines.extend([f"static lv_obj_t *make_{widget}(lv_obj_t *parent) {{",
                      f"    lv_obj_t *child = ui_{widget}(parent);",
                      "    if (!child) return NULL;",
                      *(f"    ui_{action}(child);" for action in actions),
                      "    return child;", "}"])
    return "\n".join(lines) + "\n"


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
