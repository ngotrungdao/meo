"""Offline binding recipe for one pinned immediate-mode package.

Each row selects a vendor function, an optional scalar result or destination,
and the argument sources. No C expressions come from the downloaded header.
"""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import json
import shutil

from tests.interop.bindings.native_author_tests import HANDLE, TEXT, VALUE, VOID, binding, require
from tests.interop.projects.native_discovery_inputs import digest
from native_bindings import reviewed_calls
from tests.interop.bindings.native_generation_tests import ROOT, put

HERE = Path(__file__).resolve().parent
RECORDS = ROOT / "tests/baselines/native"
FEATURES = ("NK_INCLUDE_FIXED_TYPES", "NK_INCLUDE_DEFAULT_ALLOCATOR", "NK_INCLUDE_VERTEX_BUFFER_OUTPUT")

# The four hidden operations are lifecycle steps, called by the owner only.
LIFETIME = {
    "init": ("nk_init_fixed", "int", "ctx memory size font"),
    "setup": ("nk_buffer_init_fixed", "void", "buffer block size"),
    "dispose": ("nk_buffer_free", "void", "buffer"),
    "shutdown": ("nk_free", "void", "ctx"),
}
FRAME = {
    "startInput": ("nk_input_begin", "void", "ctx"),
    "motion": ("nk_input_motion", "void", "ctx x y"),
    "button": ("nk_input_button", "void", "ctx left x y down"),
    "unicode": ("nk_input_unicode", "void", "ctx rune"),
    "endInput": ("nk_input_end", "void", "ctx"),
    "bounds": ("nk_rect", "bounds", "zero zero width height"),
    "beginWindow": ("nk_begin", "int", "ctx title rect style"),
    "row": ("nk_layout_row_dynamic", "void", "ctx rowHeight one"),
    "increment": ("nk_button_label", "int", "ctx label"),
    "edit": ("nk_edit_string", "int", "ctx field text length capacity filter"),
    "endWindow": ("nk_end", "void", "ctx"),
    "convert": ("nk_convert", "int", "ctx commands vertices indices config"),
    "resetBuffers": ("nk_buffer_clear", "void", "buffer"),
    "clearFrame": ("nk_clear", "void", "ctx"),
    "collapse": ("nk_window_collapse", "void", "ctx title minimized"),
}
SLOTS = {
    "ctx": ("address", "context"), "memory": ("field", "arena"), "size": ("flags", "BLOCK_SIZE"),
    "font": ("address", "font"), "block": ("field", "blocks", "i"), "left": ("flags", "NK_BUTTON_LEFT"),
    "zero": 0, "width": ("flags", "WIDTH"), "height": ("flags", "HEIGHT"), "rect": ("field", "bounds"),
    "title": ("literal", "MEO"),
    "style": ("flags", "NK_WINDOW_BORDER", "NK_WINDOW_MINIMIZABLE", "NK_WINDOW_NO_SCROLLBAR"),
    "rowHeight": 40, "one": 1, "field": ("flags", "NK_EDIT_FIELD"), "text": ("field", "text"),
    "length": ("address", "length"), "capacity": ("capacity", "text"), "filter": ("function", "nk_filter_default"),
    "commands": ("address", "buffers", 0), "vertices": ("address", "buffers", 1),
    "indices": ("address", "buffers", 2), "config": ("address", "config"),
    "minimized": ("choose", "minimized", "NK_MINIMIZED", "NK_MAXIMIZED"),
    "down": ("narrow", "down"), "rune": ("narrow", "rune"),
}
SCALARS = {"x", "y", "down", "rune", "label", "minimized"}


def prepare(p, header):
    pin = json.loads((RECORDS / "windows-headers.json").read_bytes())["packages"]["nk"]
    spec = json.loads((RECORDS / "workflows.json").read_bytes())["nk"]
    require(digest(header) == pin["input_sha256"], "expected the pinned Nuklear v4.13.4 header")
    manifest = p.pkg / "meo.toml"
    require(pin["defines"] == ", ".join(k + "=1" for k in FEATURES), "feature selection changed")
    put(manifest, manifest.read_text() + "defines={" + pin["defines"] + "}\n")
    shutil.copyfile(header, p.pkg / "nuklear.h")
    for name in ("provider.c", "render.h"):
        shutil.copyfile(HERE / name, p.pkg / name)
    put(p.pkg / "VERSION", "4.13.4\n")
    functions, panel, plan = operations(pin, spec)
    put(p.pkg / "panel.h", panel)
    put(p.pkg / "operations.h", plan.render())
    return functions


def operations(pin, spec, factory=reviewed_calls):
    functions = {
        "panelOpen": binding(dict(kind="owned", nullable=True, transfer="nonnull", release="panelClose"), errors="null"),
        "panelClose": binding(VOID, dict(kind="release", nullable=False)),
        "panelLength": binding(VALUE, HANDLE, errors="negative"),
        "panelByte": binding(VALUE, HANDLE, VALUE, errors="negative"),
        "panelPaint": binding(VALUE, HANDLE, errors="negative"),
        "panelWrite": binding(VALUE, HANDLE, errors="zero"),
    }
    functions["panelWrite"]["call"]["blocking"] = "may-block"
    decl = ["#pragma once", "struct Panel;", "struct Panel *panelOpen(void);",
            "void panelClose(struct Panel *);", "int panelLength(struct Panel *);",
            "int panelByte(struct Panel *, int);", "int panelPaint(struct Panel *);",
            "int panelWrite(struct Panel *);"]
    signatures = {**pin["selected_sample"], **pin["additional_functions"],
                  "nk_window_collapse": "void (struct nk_context *, const char *, enum nk_collapse_states)"}
    required = {op for group in spec["package"].values() for op in group}
    calls = {**LIFETIME, **FRAME}
    require({row[0] for row in calls.values()} == required | {"nk_window_collapse"}, "review drift")
    plan = factory(signatures, required | {"nk_window_collapse", "nk_filter_default"})
    for local, (symbol, result, slots) in calls.items():
        args = slots.split()
        scalars = [v for v in args if v in SCALARS]
        private = local in LIFETIME
        params = [("p", "struct Panel *", "receiver")]
        params.extend((key, "const char *", "borrow") if key == "label" else (key, "int", "value")
                      for key in scalars)
        if "buffer" in args and private:
            params.append(("i", "int", "value"))
        repeat = 3 if "buffer" in args and not private else None
        slots = dict(SLOTS, buffer=("address", "buffers", "each" if repeat else "i"))
        mode = {"void": None, "int": "int", "bounds": ("store", "bounds")}[result]
        proto = plan.wrapper("panel_" + local, symbol, params, [slots.get(v, v) for v in args],
                             result=mode, trace=("PANEL_STEP", local), public=not private, repeat=repeat)
        if not private:
            decl.append(proto)
            functions["panel_" + local] = binding(
                VALUE if result == "int" else VOID, HANDLE, *(TEXT if v == "label" else VALUE for v in scalars),
                errors="nonzero" if local == "convert" else "none")
    return functions, "\n".join(decl) + "\n", plan
