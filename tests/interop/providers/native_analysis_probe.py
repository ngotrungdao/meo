"""Check scoped native analysis cleanup and the build guard without a C validator."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))



def run(probe, units):
    # The fixture includes compiler.c and analysis.c under one allocation ledger.
    log = probe("native_analysis_probe", [p for p in units if p.name != "analysis.c"])
    diagnostic = "helpers/add.meo:2: external functions are not supported in package builds"
    if log.count(diagnostic) != 1 or "final 0\n" not in log:
        raise RuntimeError(log)


if __name__ == "__main__":
    from tests.compiler.analysis.frontend_context import prepare_probes
    _, probe, units = prepare_probes(__doc__)
    run(probe, units)
