"""Build a disposable Linux compiler with address and leak sanitizers."""

from pathlib import Path
import argparse
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import build  # noqa: E402


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if sys.platform != "linux":
        raise RuntimeError("Linux only")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    original = build.subprocess.run

    def sanitized(command, *positional, **keyword):
        if command and command[0] == "/usr/bin/clang":
            command = command[:1] + ["-fsanitize=address", "-fno-omit-frame-pointer"] + command[1:]
        return original(command, *positional, **keyword)

    build.subprocess.run = sanitized
    try:
        build.build_linux(Path("/usr/bin/clang"), args.output)
    finally:
        build.subprocess.run = original


if __name__ == "__main__":
    main()
