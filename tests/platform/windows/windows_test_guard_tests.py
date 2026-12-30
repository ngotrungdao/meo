"""Small negative controls. No compiler or package test is launched."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import sys
from tests.support.windows_test_guard import run


def child(code, **limits):
    return run([sys.executable, "-I", "-S", "-c", code], **limits)


if __name__ == "__main__":
    observed = {}

    def collect(samples, active, total, peak):
        for row in samples:
            assert row["image"] and "@" in row["identity"]
            assert row["peak_rss_bytes"] >= row["rss_bytes"]
            observed[row["identity"]] = max(row["private_bytes"], observed.get(row["identity"], 0))

    assert child("import time; time.sleep(.4)", measure=collect) == 0
    assert sum(v > 0 for v in observed.values()) >= 2
    print("PASS separate launcher and child private commit")
    assert child("pass") == 0
    assert child("import sys; sys.exit(17)") == 17
    assert child("""import sys
try:
    data = bytearray(96 * 1024 * 1024)
except MemoryError:
    sys.exit(42)
""", memory_mb=64) == 42
    for limit, error in ((dict(timeout=0.5), TimeoutError), (dict(handle_limit=1), RuntimeError)):
        try:
            child("import time; time.sleep(10)", **limit)
        except error as exc:
            if "Test exceeded" not in str(exc):
                raise
        else:
            raise AssertionError(limit)
    def lost(elapsed, active, started):
        if started >= 2:
            raise RuntimeError("telemetry lost")

    for code, observer, reason in (
        ("import time; time.sleep(4)", lost, "telemetry lost"),
        ("import sys, subprocess; subprocess.Popen([sys.executable, '-I', '-S', '-c', "
         "'import time; time.sleep(4)'])", lambda *args: None, "surviving descendant"),
    ):
        try:
            child(code, observe=observer, timeout=3)
        except RuntimeError as exc:
            if reason not in str(exc):
                raise
            print("PASS", reason, flush=True)
        else:
            raise AssertionError(reason)
    print("PASS exit propagation, memory refusal, timeout and handle stop")
