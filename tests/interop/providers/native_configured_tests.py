"""Configured C discovery through the installed frontend and a real Meo consumer."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import os
import sys
import tempfile

from tests.interop.projects.native_delivery_tests import TOOL, approve_scalars, example, published, put, run
from tests.interop.projects.native_project_tests import EXTERN


ENTRY = """#ifndef ADD_H
#define ADD_H
#include <stddef.h>
#include <settings.h>
#include <first.h>
#include <second.h>
#include <types.h>
#endif
"""

TYPES = """#ifndef TYPES_H
#define TYPES_H
#if FEATURE == 7 && CHOICE == 1
/// Add two integers.
int simple_add(int left, int right);
int simple_add(int, int);
#else
int fallback(void);
#endif
typedef unsigned long Word;
typedef Word Alias;
typedef int (*Visitor)(const Alias *, void *);
typedef enum { OFF = -2, AUTO, ON = 2 } Switch;
#pragma pack(push, 1)
struct Row { char tag; Alias cells[3]; };
#pragma pack(pop)
struct Forward;
typedef struct { int bits; } Wrapper;
#define LIMIT (sizeof(struct Row) + ON)
#define DECLARE(fn) int fn(const Alias * const *p, Visitor visit, int cells[4])
DECLARE(visit_all);
int variable(int, ...);
static inline int twice(int x) { return x + x; }
extern int global;
int annotated(int) __attribute__((annotate("custom")));
int obsolete(void) __attribute__((unavailable));
#endif
"""


def require(condition, detail):
    if not condition:
        raise RuntimeError(detail)


def check(compiler, work):
    root = work / "project"
    app, pkg = example(compiler, root, "unit")

    def tool(*args, error=None):
        return run(sys.executable, "-B", TOOL, "--compiler", compiler, "--root", root,
                   *args, cwd=work, error=error)

    for name in ("private headers", "other", "api"):
        (pkg / name).mkdir()
    put(pkg / "private headers/settings.h",
        "#define CHOICE 1\n#define INTERNAL 99\nint secret(void);\n")
    put(pkg / "other/settings.h", "#define CHOICE 2\n")
    put(pkg / "api/first.h", "#ifndef SHARED\n#define SHARED\nint first(void);\n#endif\n")
    put(pkg / "api/second.h", "#ifndef SHARED\n#define SHARED\nint second(void);\n#endif\n")
    put(pkg / "api/unused.h", "int not_included(void);\n")
    put(pkg / "add.h", ENTRY)
    header = pkg / "api/types.h"
    put(header, TYPES)
    manifest = pkg / "meo.toml"
    config = manifest.read_text() + 'include_dirs=["private headers","other","api"]\ndefines={FEATURE=7}\n'
    put(manifest, config)
    report, author, output = work / "report.json", work / "author.json", work / "decl.meo"
    put(pkg / "VERSION", "1.0\n")
    inspect = ("inspect", "adder/add.h", report, "--provider-version-file", "adder/VERSION")
    options = ("--public-root", "adder/api", "--constants", "LIMIT", "AUTO", "--symbols",
               "simple_add", "second", "secret", "fallback", "visit_all", "DECLARE",
               "not_included", "struct Row", "LIMIT", "AUTO", "global", "INTERNAL")
    tool(*inspect)
    entry = json.loads(report.read_bytes())["discovery"]
    require(not entry["api"] and "INTERNAL" not in entry["macros"], entry)
    tool(*inspect, *options)
    original = report.read_bytes()
    tool(*inspect, *options)
    require(report.read_bytes() == original, "unstable inspection")
    data = json.loads(original)
    surface = data["discovery"]
    api, requested = surface["api"], surface["requested"]
    require(surface["dependencies"]["adder/private headers/settings.h"] == "private"
            and "system" in surface["dependencies"].values()
            and "secret" not in api and "size_t" not in api and "INTERNAL" not in surface["macros"]
            and "adder/other/settings.h" not in data["inputs"], surface["dependencies"])
    for key, text in (("second", "guard SHARED defined at adder/api/first.h:2"),
                      ("secret", "private dependency"), ("INTERNAL", "private macro"), ("fallback", "FEATURE == 7"),
                      ("not_included", "no matching declaration"), ("global", "VarDecl"),
                      ("DECLARE", "function-like macro"), ("visit_all", "pointer ownership")):
        require(text in requested[key].get("reason", ""), (key, requested[key]))
    require("AnnotateAttr" in api["annotated"]["reason"]
            and "unavailable" in api["obsolete"]["reason"]
            and "fixed-arity" in api["variable"]["reason"] and "inline" in api["twice"]["reason"]
            and api["struct Forward"]["classification"] == "opaque", "unsafe candidate")
    sites = api["simple_add"]["sites"]
    require(len(sites) == 2 and "Add two integers" in sites[0]["documentation"]
            and sites[0]["location"]["line"] == 5 and sites[0]["begin"]["column"] == 1
            and sites[0]["end"]["column"] == 36 and list(data["declarations"]) == ["simple_add"], sites)
    visit = api["visit_all"]
    pointer, callback, array = visit["parameters"]
    require(visit["sites"][0]["spelling"]["begin"]["line"] ==
            surface["macros"]["DECLARE"]["location"]["line"] and
            visit["sites"][0]["location"]["line"] == 21 and
            pointer["pointer_depth"] == 2 and pointer["typedefs"] == ["Alias", "Word"]
            and pointer["integer_rank"] == "long" and
            [q["depth"] for q in pointer["qualifiers"] if q["qualifiers"] == "const"] == [1, 2]
            and array["declared"]["array_bounds"] == [4] and array["pointer_depth"] == 1
            and callback["function"]["convention"] == "cdecl"
            and callback["function"]["parameters"][0]["typedefs"] == ["Alias", "Word"], visit)
    enum = api[api["AUTO"]["enum"]]
    require(enum["representation"] == "int" and enum["bytes"] == 4 and api["AUTO"]["value"] == -1
            and data["constants"]["AUTO"]["value"] == -1, enum)
    word = 4 if os.name == "nt" else 8
    row = api["struct Row"]
    require(row["layout"] == dict(offsets_bits=[0, 8], size_bits=8 * (1 + 3 * word), alignment_bits=8)
            and row["fields"][1]["type"]["array_bounds"] == [3]
            and data["constants"]["LIMIT"]["value"] == 3 + 3 * word
            and any(x.get("tag") == "Wrapper" and x.get("layout") for x in api.values()), row)

    approve_scalars(tool, report, author)
    generate = ("generate", "adder/add.h", output, "--review", author)
    tool(*generate)
    approved = output.read_bytes()
    source = pkg / "src/adder/main.meo"
    put(source, source.read_text().replace(EXTERN, output.read_text()))
    run(compiler, "update", cwd=app)
    run(compiler, "build", cwd=app)
    require(run(compiler, "run", cwd=app) == "9", "real project failed")
    before = published(app)

    put(header, TYPES.replace("push, 1", "push, 8"))
    tool(*generate, error="changed")
    tool(*inspect, *options)
    changed = json.loads(report.read_bytes())["discovery"]["api"]["struct Row"]
    require(changed["layout"]["offsets_bits"] == [0, word * 8], changed)
    put(header, TYPES)
    for alternate in (config.replace("FEATURE=7", "FEATURE=6"),
                      config.replace('"private headers","other"', '"other","private headers"')):
        put(manifest, alternate)
        tool(*inspect, *options)
        active = json.loads(report.read_bytes())["discovery"]["api"]
        require("fallback" in active and "simple_add" not in active, "wrong branch")
        tool(*generate, error="changed")
    put(manifest, config)
    tool(*inspect, *options)
    tool(*inspect, "--public-root", "addapp", error="package directory")
    tool(*inspect, "--constants", "INTERNAL", error="outside public headers")
    for invalid, diagnostic in (("double simple_add(int, int);", "conflicting types"),
                                ("int bad(void) __attribute__((alien_abi));", "alien_abi")):
        put(header, TYPES + invalid + "\n")
        tool(*inspect, *options, error=diagnostic)
        tool(*generate, error=diagnostic)
        require(report.read_bytes() == original and output.read_bytes() == approved,
                "failed inspection or generation replaced a reviewed artifact")
    put(header, TYPES)
    require(published(app) == before, "inspection changed project build")
    print("PASS", data["target"], "configured C discovery, target layouts, regeneration and rollback")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="configured headers ") as temp:
        check(args.compiler.resolve(strict=True), Path(temp).resolve())
