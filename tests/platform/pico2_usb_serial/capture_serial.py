"""Offline Pico fixture inspection only; automated Windows CDC capture unsupported.

No enumeration, serial opening/configuration, writes, or worker processes.
An exact saved prefix is not evidence of a complete device stream.
"""

import argparse
from pathlib import Path
import sys


EXPECTED = (
    b"VO4_USB_TEST_BEGIN: weak_cleanup regression fixture\n"
    b"Expected Vo4 output:\ntrue\ntrue\n2\ntrue\n3\n0\n"
    b"VO4_USB_ENTRY_RETURNED_ZERO\n"
)


def classify(data):
    """Compare saved bytes, never infer stream completeness from file EOF."""
    normalized = data.replace(b"\r\n", b"\n")
    if b"VO4_USB_ENTRY_RETURNED_NONZERO" in normalized:
        return "FAIL: nonzero entrypoint in saved bytes"
    if normalized == EXPECTED:
        return ("INCONCLUSIVE: saved bytes equal fixture; stream completion and "
                "trailing bytes are not established")
    if b"VO4_USB_ENTRY_RETURNED_ZERO" in normalized:
        return "FAIL: saved output differs from fixture"
    return "INCONCLUSIVE: missing output or completion marker in saved bytes"


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", help="existing regular raw capture file (read only)")
    # Accept old commands solely to give an explicit unsupported diagnostic.
    # They must not create output, enumerate, open a port, or launch a worker.
    parser.add_argument("--serial", help="unsupported legacy capture option")
    parser.add_argument("--output", help="unsupported legacy output option; never opened")
    parser.add_argument("--seconds", help=argparse.SUPPRESS)
    parser.add_argument("--wait-device", help=argparse.SUPPRESS)
    parser.add_argument("--worker", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args(argv)
    if any(value is not None for value in (
            args.serial, args.output, args.seconds, args.wait_device)) or args.worker:
        print("UNSUPPORTED: automated Windows serial capture removed; COM-name "
              "identity cannot be assured across reassignment. No device opened, "
              "no output created, no worker started.")
        return 3
    if args.input is None:
        parser.error("provide --input for offline inspection; hardware capture is unsupported")
    try:
        path = Path(args.input)
        if not path.is_file():
            raise OSError("input must be an existing regular capture file")
        data = path.read_bytes()
    except (OSError, ValueError) as error:
        print("INSPECTION_ERROR:", repr(error))
        return 3
    print("BYTES", len(data))
    print(repr(data))
    print("STREAM_UNVERIFIED: file EOF is not device EOF; unconsumed driver/device "
          "buffers, lost bytes, and prior capture/cleanup errors are unknown.")
    print(classify(data))
    # No success exit: this tool has no evidence of complete stream capture.
    return 2


if __name__ == "__main__":
    sys.exit(main())
