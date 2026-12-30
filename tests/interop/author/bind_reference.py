"""Count C++ dynamic tables in a disposable build without modifying the rollback binary."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
import tests

import argparse
import json
import re
import shutil
import subprocess
import sys
import tempfile

from tests.interop.author.bind_tests import ROOT, fingerprint, require

import build_bind_reference as build_bind


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--clang", type=Path, required=True)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    reference = args.reference.resolve(strict=True)
    results = {"reference": fingerprint(reference)}
    with tempfile.TemporaryDirectory(prefix="table probe ") as tmp:
        root = Path(tmp)
        for pattern in ("*.cpp", "*.hpp"):
            for source in build_bind.SRC.glob(pattern):
                shutil.copyfile(source, root/source.name)
        for name, key, change in [
            ("value.hpp", "Table() { ++live; }",
             "inline static size_t total = 0, peak = 0;\n"
             "    Table() { ++total; if (++live > peak) peak = live; }"),
            ("main.cpp", "return status;",
             'std::cerr << "tables " << Table::total << " peak " << Table::peak << " live " '
             '<< Table::live << "\\n";\n    return status;')
        ]:
            path = root/name
            data = path.read_text(encoding="utf8")
            require(data.count(key) == 1, name)
            path.write_bytes(data.replace(key, change).encode())
        binary = root/reference.name
        build_bind.build(binary, args.clang.resolve(), root/"obj", native_source=root)
        for slots in ("2", "0"):
            calls = []
            for exe in (reference, binary):
                call = subprocess.run([exe, "generate-support", "probe.h", "--prefix", "Probe",
                                       "--slots", slots], cwd=root, capture_output=True, timeout=30)
                path = root/"probe.h"
                data = path.read_bytes() if path.exists() else None
                if data is not None:
                    path.unlink()
                require(call.returncode == int(slots == "0") and bool(data) == (slots == "2"), call)
                err = call.stderr
                if exe == binary:
                    match = re.search(rb"tables (\d+) peak (\d+) live 0\r?\n$", err)
                    require(match and int(match[1]) >= int(match[2]) > 0, err)
                    err = err[:match.start()]
                    results[slots] = dict(created=int(match[1]), peak=int(match[2]), live=0)
                calls.append((call.stdout, err, data))
            require(calls[0] == calls[1], slots)
    args.report.write_text(json.dumps(results, indent=2)+"\n", encoding="utf8")
    print("PASS C++ table allocations", results)


if __name__ == "__main__":
    main()
