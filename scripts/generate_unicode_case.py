#!/usr/bin/env python3
"""Generate runtime case tables from the Unicode 17.0.0 character database."""

import argparse
from pathlib import Path
import tempfile


ROOT = Path(__file__).resolve().parent.parent


def read_fields(directory, name):
    with (directory / name).open(encoding="utf-8-sig") as source:
        for line in source:
            data = line.split("#", 1)[0].strip()
            if data:
                yield [field.strip() for field in data.split(";")]


def set_mapping(mapping, source, target):
    if not target:
        return
    values = tuple(int(value, 16) for value in target.split())
    if len(values) > 3:
        raise ValueError(f"Unexpected mapping length for {source}")
    if len(values) == 1 and values[0] == source:
        mapping.pop(source, None)
    else:
        mapping[source] = values


def generate(directory):
    maps = {name: {} for name in ("lower", "upper", "title", "fold")}
    for fields in read_fields(directory, "UnicodeData.txt"):
        source = int(fields[0], 16)
        set_mapping(maps["lower"], source, fields[13])
        set_mapping(maps["upper"], source, fields[12])
        set_mapping(maps["title"], source, fields[14])
    for fields in read_fields(directory, "SpecialCasing.txt"):
        if fields[4]:
            continue
        source = int(fields[0], 16)
        set_mapping(maps["lower"], source, fields[1])
        set_mapping(maps["title"], source, fields[2])
        set_mapping(maps["upper"], source, fields[3])
    for fields in read_fields(directory, "CaseFolding.txt"):
        if fields[1] in ("C", "F"):
            set_mapping(maps["fold"], int(fields[0], 16), fields[2])

    lines = ["/* Generated from Unicode 17.0.0 Character Database. See the license below."]
    with (directory / "license.txt").open(encoding="utf-8-sig") as license_file:
        lines.extend(license_file.read().splitlines())
    lines.extend([
        "*/",
        "typedef struct { uint32_t first, last, mapped[3]; unsigned length; } MeoCaseMapping;",
        "typedef struct { uint32_t first, last; } MeoCaseRange;",
    ])
    for name in ("lower", "upper", "title", "fold"):
        lines.append(f"static const MeoCaseMapping meo_case_{name}[] = {{")
        keys = sorted(maps[name])
        i = 0
        while i < len(keys):
            first = last = keys[i]
            mapped = maps[name][first]
            while len(mapped) == 1 and i + 1 < len(keys) and keys[i + 1] == last + 1:
                next_mapping = maps[name][keys[i + 1]]
                if len(next_mapping) != 1 or next_mapping[0] != mapped[0] + (last + 1 - first):
                    break
                i += 1
                last = keys[i]
            values = ", ".join(f"0x{value:X}" for value in mapped)
            lines.append(f"    {{0x{first:X}, 0x{last:X}, {{{values}}}, {len(mapped)}}},")
            i += 1
        lines.append("};")

    properties = {"Cased": [], "Case_Ignorable": []}
    for fields in read_fields(directory, "DerivedCoreProperties.txt"):
        if fields[1] in properties:
            bounds = fields[0].split("..")
            properties[fields[1]].append(f"    {{0x{bounds[0]}, 0x{bounds[-1]}}},")
    for name in ("Cased", "Case_Ignorable"):
        lines.append(f"static const MeoCaseRange meo_case_{name.lower()}[] = {{")
        lines.extend(properties[name])
        lines.append("};")

    return "\n".join(["#ifndef MEO_UNICODE_CASE_DATA_H", "#define MEO_UNICODE_CASE_DATA_H",
                      *lines, "#endif", ""])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("data_directory", type=Path, help="directory containing the Unicode 17.0.0 UCD files and license.txt")
    arguments = parser.parse_args()
    output = ROOT / "stdlib" / "text" / "native" / "unicode" / "unicode_case_data.h"
    content = generate(arguments.data_directory)
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", newline="\n",
                                         dir=output.parent, delete=False) as destination:
            temporary = Path(destination.name)
            destination.write(content)
        temporary.replace(output)
    finally:
        if temporary is not None and temporary.exists():
            temporary.unlink()


if __name__ == "__main__":
    main()
