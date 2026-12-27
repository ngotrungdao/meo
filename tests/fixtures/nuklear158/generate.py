"""Offline binding recipe for one pinned immediate-mode package.

Each row selects a vendor function, an optional scalar result or destination,
and the argument sources. No C expressions come from the downloaded header.
"""
import json
from pathlib import Path
import shutil

from native_author_tests import HANDLE, TEXT, VALUE, VOID, binding, require
from native_discovery_inputs import digest
from native_generation_tests import ROOT, put

HERE = Path(__file__).parent
RECORDS = ROOT / "docs/records/phase-15"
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
    "ctx": "&p->context", "memory": "p->arena", "size": "BLOCK_SIZE", "font": "&p->font",
    "buffer": "&p->buffers[i]", "block": "p->blocks[i]", "left": "NK_BUTTON_LEFT",
    "zero": "0", "width": "WIDTH", "height": "HEIGHT", "rect": "p->bounds",
    "title": '"MEO"', "style": "NK_WINDOW_BORDER | NK_WINDOW_MINIMIZABLE | NK_WINDOW_NO_SCROLLBAR",
    "rowHeight": "40", "one": "1",
    "field": "NK_EDIT_FIELD", "text": "p->text", "length": "&p->length",
    "capacity": "sizeof p->text", "filter": "nk_filter_default",
    "commands": "&p->buffers[0]", "vertices": "&p->buffers[1]", "indices": "&p->buffers[2]",
    "config": "&p->config", "minimized": "minimized ? NK_MINIMIZED : NK_MAXIMIZED",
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
    unit = [f'_Static_assert(__builtin_types_compatible_p(__typeof__({symbol}), {signatures[symbol]}),'
            f' "review {symbol}");' for symbol in sorted(required | {"nk_window_collapse", "nk_filter_default"})]
    for name, (symbol, result, slots) in calls.items():
        args = slots.split()
        scalars = [v for v in args if v in SCALARS]
        private = name in LIFETIME
        params = ["struct Panel *p", *("const char *label" if v == "label" else "int " + v
                                      for v in scalars)]
        if "buffer" in args and private:
            params.append("int i")
        ret = "int" if result == "int" else "void"
        signature = f"{ret} panel_{name}({', '.join(params)})"
        if not private:
            decl.append(signature + ";")
            functions["panel_" + name] = binding(
                VALUE if ret == "int" else VOID, HANDLE, *(TEXT if v == "label" else VALUE for v in scalars),
                errors="nonzero" if name == "convert" else "none")
        unit.append(("static " if private else "") + signature + " {")
        unit.append(f"    PANEL_STEP({name});")
        source = ", ".join(SLOTS.get(v, v) if v in SCALARS else SLOTS[v] for v in args)
        prefix = {"void": "", "int": "return (int)", "bounds": "p->bounds = "}[result]
        if "buffer" in args and not private:
            prefix = "for (int i = 0; i < 3; ++i) "
        unit.extend([f"    {prefix}{symbol}({source});", "}"])
    put(p.pkg / "panel.h", "\n".join(decl) + "\n")
    put(p.pkg / "operations.h", "\n".join(unit) + "\n")
    return functions
