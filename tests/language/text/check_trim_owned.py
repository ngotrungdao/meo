"""Verify the tracked trim result sink and owned-result runtime cases."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.compiler import probe_command


import argparse
import re
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    cc = probe_command(args.compiler, args.cc)
    source = TESTS / "language/text/runtime/phase9_trim_owned.meo"
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        generated, executable = root / "trim.c", root / ("trim-check" + args.compiler.suffix)
        subprocess.run([args.compiler.resolve(), "--emit-c", source, generated],
                       check=True, capture_output=True, text=True)
        code = generated.read_text(encoding="utf-8")
        assert code.count("static void meo_text_trim_into(") == 1
        for helper in ("meo_text_trim_into", "meo_text_trim_space"):
            assert re.search(helper + r"\(&meo_sink_\d+, ", code)
        states = re.findall(r"MeoSinkState meo_state_\d+ = \{&(meo_tmp_\d+), &(meo_tmp_\d+), 0\}", code)
        assert len(states) >= 2
        for output, scratch in states:
            for slot in (output, scratch):
                assert re.search(r"meo_track_text\([^,]+, &" + slot + r"\);", code)
        subprocess.run([*cc, "-std=c99", generated, "-lm", "-o", executable],
                       check=True, capture_output=True, text=True)
        subprocess.run([executable], check=True, capture_output=True, text=True)
    print("PASS one tracked sink, trim aliases and independent owned results")


if __name__ == "__main__":
    main()
