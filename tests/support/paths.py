"""Resolve computed filenames in suites that span multiple features."""
from functools import lru_cache
from pathlib import Path
import json

TESTS = Path(__file__).resolve().parents[1]


@lru_cache(maxsize=1)
def _inputs():
    inputs = json.loads((TESTS / "support/inputs.json").read_text(encoding="utf8"))
    runtime = json.loads((TESTS / "runtime/cases/runtime_cases.json").read_text(encoding="utf8"))
    rejected = json.loads((TESTS / "language/diagnostics/rejection_cases.json").read_text(encoding="utf8"))
    for case in runtime:
        if "FixtureRoot" not in case and len(case["Sources"]) == 1:
            path = case["Sources"][0]
            if Path(path).stem == case["Name"]:
                inputs.setdefault(Path(path).name, path)
    for name, path in rejected["sources"].items():
        inputs.setdefault(name + ".meo", path)
    return inputs


def input_path(name):
    key, _, rest = Path(name).as_posix().partition("/")
    try:
        path = _inputs()[key]
    except KeyError:
        raise ValueError(f"Unregistered cross-suite input {name}") from None
    return TESTS / path / rest
