"""Run the existing document and numeric vectors before the iOS lifecycle marker."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import tempfile
from tests.platform.apple import run_ios_simulator_tests as ios


def main():
    fixtures = TESTS
    documents = (fixtures / "stdlib/packages/installed_packages/documents.meo").read_text(encoding="utf8")
    wave = (fixtures / "stdlib/utilities/codec/wave.meo").read_text(encoding="utf8")
    smoke = ios.FIXTURE.read_text(encoding="utf8")
    protocol = (fixtures / "stdlib/network/loopback/protocol.meo").read_text(encoding="utf8")
    mobile = (fixtures / "integration/mobile/runtime/mobile_lifetime.meo").read_text(encoding="utf8")
    sources = [mobile, protocol.replace("Failed", "ProtocolFailure"), documents.replace("Failed", "DocumentFailure").replace("void main()", "void documents()")
               .replace("print(42);", "return;"),
               wave.replace("void main()", "void wave()").replace('print("wave-ok");', "return;"),
               smoke.replace("void main() {", 'void main() { documents(); wave(); lifecycle(); unavailableProcess("unsupported", "/meo-no-such-executable"); protocol();')]
    imports = ["import std.console { print };"]
    body = []
    for source in sources:
        for line in source.replace(imports[0], "").splitlines():
            if line.startswith("import "):
                imports.append(line)
            else:
                body.append(line)
    with tempfile.TemporaryDirectory() as folder:
        original = ios.FIXTURE
        try:
            ios.FIXTURE = Path(folder) / "mobile.meo"
            ios.FIXTURE.write_text("\n".join(imports + body), encoding="utf8")
            ios.main()
        finally:
            ios.FIXTURE = original


if __name__ == "__main__":
    main()
