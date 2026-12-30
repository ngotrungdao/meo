"""Freeze reviewed sample inputs and typed plans, never a generated package."""
import inspect
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "tests"
RECORD = ROOT / "tests/baselines/native"
sys.path[:0] = [str(p) for p in (ROOT, ROOT / "scripts",
                                  FIXTURES / "integration/graphics/nuklear158", FIXTURES / "interop/providers/lvgl159")]
from tests.interop.bindings.native_generation_tests import SQLITE, sqlite_decisions
from native_bindings import reviewed_calls
import generate as panel
import recipe as tree
import vendor


def typed(value):
    if isinstance(value, tuple):
        return {"tuple": list(map(typed, value))}
    if isinstance(value, list):
        return list(map(typed, value))
    return value


class Recipe:
    def __init__(self, signatures, required):
        self.plan = reviewed_calls(signatures, required)
        self.function = self.plan.function
        self.data = dict(signatures={k: signatures[k] for k in sorted(required)}, steps=[])

    def record(self, fn, *args, **kwargs):
        values = inspect.signature(fn).bind(*args, **kwargs)
        values.apply_defaults()
        self.data["steps"].append([fn.__name__, *map(typed, values.arguments.values())])
        return fn(*args, **kwargs)

    def wrapper(self, *args, **kwargs):
        return self.record(self.plan.wrapper, *args, **kwargs)

    def construct(self, *args, **kwargs):
        return self.record(self.plan.construct, *args, **kwargs)

    def render(self):
        return self.data


def sample(folder, version, decisions, files, **extra):
    source = FIXTURES / folder
    return dict(files={name: (source / name).read_text(encoding="utf8") for name in files},
                version=version, functions=decisions, **extra)


def recipes():
    nk = json.loads((RECORD / "windows-headers.json").read_bytes())["packages"]["nk"]
    spec = json.loads((RECORD / "workflows.json").read_bytes())["nk"]
    options, header, calls = panel.operations(nk, spec, Recipe)
    return dict(
        database=dict(version="3.55.0", files={"api.meo": SQLITE}, functions=sqlite_decisions(),
                      sha256="c3408626159420e3096ff78825648787eb92e3e1250ecbae1ea096cfeb1fd782"),
        canvas=sample("integration/graphics/nuklear158", "4.13.4", options, ["api.meo", "provider.c", "render.h"],
                      sha256=nk["input_sha256"], defines=nk["defines"], plan=calls.data,
                      declarations=header.splitlines()[:8]),
        widgets=sample("interop/providers/lvgl159", "9.6.1", tree.decisions(), ["api.meo", "provider.c", "tree.h"],
                       sha256=vendor.PIN["input_sha256"], flags=vendor.FLAGS, units=vendor.UNITS,
                       plan=tree.calls(Recipe)))


if __name__ == "__main__":
    text = json.dumps(recipes(), sort_keys=True, separators=(",", ":"))
    Path(sys.argv[1]).write_text(json.dumps(text), encoding="ascii")
