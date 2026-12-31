"""Prove that the production dependency gate fails on disposable mutations."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[1]

import hashlib
import shutil
import subprocess
import sys
import tempfile

ROOT = TESTS.parent


def check(root, *expected, report=None):
    cmd = [sys.executable, "-B", root / "scripts/check_architecture.py"]
    if report:
        cmd.extend(["--report", report])
    proc = subprocess.run(cmd, cwd=root, capture_output=True, text=True, timeout=60)
    message = proc.stdout + proc.stderr
    if proc.returncode != (1 if expected else 0) or any(s not in message for s in expected):
        raise RuntimeError(message)
    if not expected:
        print(message.strip())


def main():
    with tempfile.TemporaryDirectory(prefix="meo-architecture-") as folder:
        root = Path(folder)
        report = root / "graph.txt"
        check(ROOT, report=report)
        print("Graph SHA-256", hashlib.sha256(report.read_bytes()).hexdigest())
        for tree in ("compiler", "scripts", "stdlib", "driver", "runtime"):
            shutil.copytree(ROOT / tree, root / tree, ignore=shutil.ignore_patterns("__pycache__"))
        lexer = root / "compiler/src/frontend/lexer.c"
        original = lexer.read_bytes()
        with lexer.open("a", encoding="utf8") as f:
            f.write('''
/* emit_program(0) */
#include "../driver/common/source_build.h"
void boundary_probe(void) {
    emit_program(0);
    meo_context->functions = 0;
    system("clang");
}
''')
        # A semantic rule must remain usable without opening a C writer.
        rules = root / "compiler/src/sema/sema_capabilities.c"
        saved_rules = rules.read_bytes()
        with rules.open("a", encoding="utf8") as f:
            f.write("\nvoid rule_probe(void) { emit_c_lowering_expect(0, 0, 0); }\n")
        runtime = root / "runtime/concurrency/task_runtime.h"
        saved = runtime.read_bytes()
        with runtime.open("a", encoding="utf8") as f:
            f.write('\n"void runtime_probe(void) { emit_program(0); }\\n"\n')
        check(root, "unapproved include compiler/src/frontend/lexer.c driver/common/source_build.h",
              "boundary_probe->emit_program", "unapproved context compiler/src/frontend/lexer.c boundary_probe->functions",
              "boundary_probe->system",
              "runtime_probe->emit_program", "rule_probe->emit_c_lowering_expect")
        rules.write_bytes(saved_rules)
        lexer.write_bytes(original)
        runtime.write_bytes(saved)
        probe = root / "stdlib/native/boundary_probe.meo"
        probe.write_text("import std.net;\n", encoding="utf8")
        policy = root / "scripts/architecture.edges"
        with policy.open("a", encoding="utf8") as f:
            f.write("\nstate compiler/src/frontend/lexer.c obsolete_probe->functions\n")
        table = root / "stdlib/text/native/unicode/combining.h"
        with table.open("a", encoding="utf8") as f:
            f.write("\n")
        check(root, "obsolete state compiler/src/frontend/lexer.c obsolete_probe->functions",
              "unapproved import stdlib/native/boundary_probe.meo std.net",
              "unapproved generated stdlib/text/native/unicode/combining.h")
        with (root / "compiler/src/embedded_basic.h").open("a", encoding="utf8") as f:
            f.write("\n")
        check(root, "stale embedded_basic.h")
    print("PASS seven forbidden edges, obsolete exception and two stale artifacts")


if __name__ == "__main__":
    main()
