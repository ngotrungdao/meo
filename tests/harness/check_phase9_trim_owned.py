"""Verify the tracked trim result sink and owned-result runtime cases."""

from pathlib import Path
import argparse
import re
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    source = Path(__file__).resolve().parents[1] / "fixtures/phase9_trim_owned.vo4"
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        generated, executable = root / "trim.c", root / "trim-check"
        subprocess.run([args.compiler.resolve(), "--emit-c", source, generated],
                       check=True, capture_output=True, text=True)
        code = generated.read_text(encoding="utf-8")
        assert code.count("static void vo_text_trim_into(") == 1
        calls = re.findall(r"vo_text_trim_into\(&vo_text_result_\d+, vo_text_span\(", code)
        assert len(calls) >= 2
        for match in re.finditer(r"VoTextResult (vo_text_result_\d+) = \{&(vo_tmp_\d+)\};", code):
            prefix = code[max(0, match.start() - 160):match.start()]
            assert f"vo_track_text(" in prefix and f"&{match.group(2)}" in prefix
        subprocess.run([args.cc.resolve(), "-std=c99", generated, "-lm", "-o", executable],
                       check=True, capture_output=True, text=True)
        subprocess.run([executable], check=True, capture_output=True, text=True)
    print("PASS one tracked sink, trim aliases and independent owned results")


if __name__ == "__main__":
    main()
