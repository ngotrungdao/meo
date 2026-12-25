"""Generate optional normalization, combining and word-break tables from the flattened Unicode 17.0.0 UCD."""
from pathlib import Path
import sys
from generate_unicode_case import ROOT, read_fields


def spans(fields):
    lo, *hi = fields[0].split("..")
    return int(lo, 16), int(hi[0] if hi else lo, 16)


def generate(directory):
    def save(name, lines):
        guard = "MEO_" + name.upper() + "_H"
        data = [f"#ifndef {guard}", f"#define {guard}", "/* Unicode 17.0.0",
                (directory / "license.txt").read_text(encoding="utf-8-sig"), "*/", *lines, "#endif", ""]
        (ROOT / "stdlib/text/native/unicode" / (name + ".h")).write_bytes("\n".join(data).encode())

    def ranges(name, rows):
        return [f"static const MeoUnicodeRange {name}[] = {{",
                *[f"    {{{a},{b},{v}}}," for a, b, v in sorted(rows)], "};"]

    def prop(file, key):
        return ranges("meo_" + key.lower(), [(*spans(f), 1) for f in read_fields(directory, file) if f[1] == key])

    excluded = set()
    for f in read_fields(directory, "DerivedNormalizationProps.txt"):
        if f[1] == "Full_Composition_Exclusion":
            a, b = spans(f)
            excluded.update(range(a, b + 1))
    pairs, mappings, values, combining = [], [], [], []
    for f in read_fields(directory, "UnicodeData.txt"):
        cp = int(f[0], 16)
        if int(f[3]):
            combining.append((cp, cp, int(f[3])))
        if f[5]:
            parts = f[5].split()
            compat = int(parts[0].startswith("<"))
            seq = [int(x, 16) for x in parts[compat:]]
            if not compat and len(seq) == 2 and cp not in excluded:
                pairs.append((*seq, cp))
            mappings.append(f"    {{{cp},{len(values)},{len(seq)},{compat}}},")
            values.extend(seq)
    save("normalization_data", [
        "static const uint32_t meo_parts[] = {",
        *[",".join(map(str, values[i:i+16])) + "," for i in range(0, len(values), 16)], "};",
        "static const struct { uint32_t cp, start, length, compat; } meo_decomp[] = {",
        *mappings, "};",
        "static const struct { uint32_t a, b, cp; } meo_pairs[] = {",
        *[f"    {{{a},{b},{cp}}}," for a, b, cp in sorted(pairs)], "};"])
    save("combining", [
        "typedef struct { uint32_t first, last, value; } MeoUnicodeRange;",
        "#define MEO_LEN(a) (sizeof(a) / sizeof(*(a)))",
        "static unsigned meo_property(const MeoUnicodeRange *rows, size_t n, uint32_t cp) {",
        "    size_t lo = 0;",
        "    while (lo < n) {",
        "        size_t mid = lo + (n - lo) / 2;",
        "        if (cp < rows[mid].first) n = mid;",
        "        else if (cp > rows[mid].last) lo = mid + 1;",
        "        else return rows[mid].value;",
        "    }",
        "    return 0;",
        "}",
        "#define MEO_PROP(rows, cp) meo_property(rows, MEO_LEN(rows), cp)",
        *ranges("meo_ccc_table", combining),
        "#define meo_ccc(cp) MEO_PROP(meo_ccc_table, cp)",
        *prop("PropList.txt", "Soft_Dotted")])
    words = [(*spans(f), "WB_" + f[1]) for f in read_fields(directory, "WordBreakProperty.txt")]
    save("word_data", ["enum { WB_Other, " + ", ".join(sorted({v for _, _, v in words})) + " };",
                       *ranges("meo_word_property", words), *prop("emoji-data.txt", "Extended_Pictographic")])


if __name__ == "__main__":
    generate(Path(sys.argv[1]))
