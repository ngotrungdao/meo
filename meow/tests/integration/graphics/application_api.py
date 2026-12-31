"""Check the application coverage review against the pinned public API.

Include conditional declarations even when the package disables the feature.
An upstream name in a family does not imply a one-to-one binding.
"""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[4] / "tests"

import argparse
from collections import Counter
import hashlib
import re

ROOT = TESTS.parent
PACKAGE = ROOT / "meow/packages/nuklear"
REVIEW = ROOT / "meow/tests/integration/graphics/application_api/coverage.txt"
KINDS = ("route", "partial", "gap", "private")

# Upstream prefixes, then the public operations associated with the family.
FAMILIES = {
    "Lifecycle": ("init free clear set", "close clear"),
    "Input": ("input", "beginInput endInput cancelInput key pointer mouse wheel scroll unicode "
              "keyState pointerState hitTest hoverDelay"),
    "Windows": ("begin end window", "beginWindow beginPanel windowBounds collapse focusWindow "
                "closeWindow setWindowBounds isClosed isCollapsed isFocused scrollTo scrollOffset "
                "windowScroll contentBounds isHidden showWindow hasFocus windowHovered anyWindowHovered"),
    "Layout": ("layout widget spacing spacer group item", "row columns ratios minimumColumns "
               "spacing bounds beginFree place begin end beginGroup scrollGroupTo groupScroll "
               "freeBounds toScreen toLocal widgetHit beginDisabled anyItemActive focusId focusStop minimumRow pixelRatio"),
    "Lists": ("list select selectable tree", "beginList selectable imageSelectable symbolSelectable beginTree "
              "beginImageTree beginStateTree beginImageStateTree beginSelectableTree beginSelectableImageTree"),
    "Popups": ("combo combobox contextual popup menu menubar tooltip tooltipf tooltipfv do",
               "beginMenuBar beginContextMenu beginDialog menuItem dismiss navigate tooltip delayedTooltip beginTooltip "
               "beginColorCombo beginSymbolPopup beginImagePopup imageMenuItem symbolMenuItem popupScroll scrollPopupTo"),
    "Labels": ("text value label labelf labelfv link", "label alignedLabel wrappedLabel link"),
    "Buttons": ("button checkbox check radio option", "button focusButton symbolButton imageButton checkbox radio "
                "repeatButton colorButton alignedCheckbox alignedRadio"),
    "Editing": ("edit textedit filter", "edit field focusField insertText copySelection"),
    "Numbers": ("property propertyi propertyd propertyf slider slide progress prog knob",
                "intProperty floatProperty slider intSlider floatSlider progress intKnob floatKnob"),
    "Colors": ("color colorf rgb rgba hsv hsva", "colorPicker packColor fromRgba fromHsva toRgba toHsva "
               "scaleColor parseColor colorHex"),
    "Charts": ("chart plot", "chart chartSeries beginChart addChartSeries chartPoint"),
    "Style": ("style", "theme pushStyle pushButtonStyle pushButtonLayout palette defaultStyle styleColorName "
              "pushImageSkin pushNineSliceSkin pushHiddenSkin loadCursor setCursor showCursor"),
    "Fonts": ("font", "font bake bakeStrokes bakeGrid copyAtlas atlasWidth atlasHeight commitFont measure hasGlyph"),
    "Images": ("image subimage nine sub9slice", "registerImage image unregisterImage registerTexture subImage "
               "removeSubImage tintedImage"),
    "Canvas": ("draw stroke fill push rule", "beginCanvas drawLine drawRect drawEllipse drawPath drawText drawImage "
               "drawNineSlice drawRoundedRect drawGradient drawTriangle drawCurve drawArc fillPolygon divider"),
    "Output": ("convert", "convert batch copyVertices copyIndices"),
    "Utilities": ("str strfilter stricmp stricmpn strlen strmatch strtod strtof strtoi utf "
                  "buffer handle murmur vec2 vec2i vec2iv vec2v rect recti rectiv rectv recta triangle get", ""),
}


def read_review(path, methods, groups):
    """Require an explicit decision per name, even for disabled declarations."""
    review = {}
    family = None
    for number, line in enumerate(path.read_text(encoding="utf8").splitlines(), 1):
        where = f"{path}:{number}"
        if line.startswith("# "):
            family = line[2:]
            continue
        fields = [field.strip() for field in line.split("|")]
        if family not in groups or len(fields) != 4 or not all(fields):
            raise ValueError(f"{where}: expected family and four nonempty fields")
        kind, surface, note, names = fields
        if kind not in KINDS or (kind in ("gap", "private")) != (surface == "-"):
            raise ValueError(f"{where}: invalid coverage classification or missing Meo method")
        if surface != "-" and not set(surface.split()) <= methods:
            raise ValueError(f"{where}: unknown Context method in {surface}")
        for suffix in names.split():
            name = "nk_" + suffix
            if name in review or name not in groups[family]:
                raise ValueError(f"{where}: duplicate or unexpected {family} entry {name}")
            review[name] = kind, surface, note
    missing = sorted(set().union(*groups.values()) - review.keys())
    if missing:
        raise ValueError(f"{path}: unreviewed functions {missing}")
    return review


def inventory(path, verbose):
    raw = path.read_bytes()
    pin = re.search(r'^PIN = "([0-9a-f]{64})"', (PACKAGE / "prepare.py").read_text(), re.M)
    if not pin or hashlib.sha256(raw).hexdigest() != pin[1]:
        raise ValueError("expected pinned Nuklear header")
    declarations = raw.decode("utf8").split("#ifdef NK_IMPLEMENTATION", 1)[0]
    functions = set(re.findall(r"^NK_API\s+[\w *]+?\b(nk_\w+)\s*\(", declarations, re.M))
    api = (PACKAGE / "src/nuklear/api.meo").read_text(encoding="utf8").split("public class Context")[1]
    methods = set(re.findall(r"^    \w+ ([a-z]\w+)\(", api, re.M))
    mapped = set()
    prefixes = {}
    groups = {}
    for family, (keys, names) in FAMILIES.items():
        groups[family] = []
        for key in keys.split():
            if key in prefixes:
                raise ValueError(f"duplicate prefix {key}")
            prefixes[key] = family
        mapped.update(names.split())
    for name in sorted(functions):
        key = name.split("_")[1]
        if name.startswith(("nk__", "nk_draw_list_")):
            key = "convert"
        groups[prefixes[key]].append(name)
    if len(functions) != 567 or mapped != methods:
        raise ValueError(f"review {len(functions)} declarations and methods {mapped ^ methods}")
    review = read_review(REVIEW, methods, groups)
    total = Counter()
    for family, group in groups.items():
        counts = Counter(review[name][0] for name in group)
        total.update(counts)
        print(f"{family} {len(group)} | {FAMILIES[family][1] or 'private'}")
        print("  " + ", ".join(f"{counts[k]} {k}" for k in KINDS))
        if verbose:
            for name in group:
                print("  " + " | ".join((name, *review[name])))
    print("Review by declaration: " + ", ".join(f"{total[k]} {k}" for k in KINDS))
    print(f"PASS {len(functions)} upstream names, {len(methods)} public Context methods")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--header", type=Path, required=True)
    parser.add_argument("--list", action="store_true")
    args = parser.parse_args()
    inventory(args.header, args.list)
