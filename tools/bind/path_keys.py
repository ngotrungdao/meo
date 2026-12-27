"""Build canonical caseless key tables for release path collision detection."""
from pathlib import Path
import sys
import unicodedata as ucd


def table():
    yield "// Derived from Unicode " + ucd.unidata_version
    yield "static constexpr Mapping mappings[] = {"
    for c in range(0x110000):
        # Hangul syllables are decomposed algorithmically.
        if 0xac00 <= c < 0xd7a4:
            continue
        ch = chr(c)
        key = ucd.normalize("NFD", ch.casefold())
        order = ucd.combining(ch)
        if key == ch and not order:
            continue
        if not 0 < len(key) <= 4:
            raise ValueError("unexpected Unicode mapping width")
        yield "{%d,%d,{%s}}," % (c, order, ",".join(str(ord(k)) for k in key))
    yield "};"


if __name__ == "__main__":
    Path(sys.argv[1]).write_text("\n".join(table()), encoding="ascii")
