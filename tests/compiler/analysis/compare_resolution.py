"""Compare Phase 9.2 C output and diagnostics from one shared source path."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import difflib
import shutil
import subprocess
import sys
import tempfile


from tests.language.classes.string_method_tests import interaction_program, invalid_calls
from tests.runtime.cases.runtime_selection import benchmark_cases


def emit(compiler, source, output):
    return subprocess.run([str(compiler), "--emit-c", str(source), str(output)],
                          capture_output=True, text=True, timeout=30)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--candidate", type=Path, required=True)
    libraries = parser.add_mutually_exclusive_group()
    libraries.add_argument("--matched-stdlib", action="store_true",
                           help="Use each compiler's own stdlib at the same temporary path")
    libraries.add_argument("--stdlib-from", type=Path,
                        help="Use this installed distribution for both compilers")
    args = parser.parse_args()
    reference, candidate = args.reference.resolve(), args.candidate.resolve()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory).resolve()
        shared = root / reference.name
        library = root / "stdlib"
        shutil.copytree((args.stdlib_from or reference.parent / "stdlib").resolve(), library)
        active = reference
        if args.matched_stdlib:
            shutil.copytree(candidate.parent / "stdlib", root / "alternate")

        def install(compiler):
            nonlocal active
            if args.matched_stdlib and active != compiler:
                # Keep generated trace paths identical across distribution revisions.
                library.rename(root / "previous")
                (root / "alternate").rename(library)
                (root / "previous").rename(root / "alternate")
                active = compiler
            shutil.copy2(compiler, shared)

        source = root / "main.meo"
        old, new = root / "reference.c", root / "candidate.c"
        programs = {name: value[0] for name, value in benchmark_cases().items()}
        programs["interactions"] = interaction_program()
        for name, program in programs.items():
            source.write_text(program, encoding="utf-8")
            for compiler, output in ((reference, old), (candidate, new)):
                install(compiler)
                result = emit(shared, source, output)
                if result.returncode:
                    raise RuntimeError(f"{name}: {compiler}: {result.stderr}")
            if old.read_bytes() != new.read_bytes():
                difference = "".join(list(difflib.unified_diff(
                    old.read_text(encoding="utf-8").splitlines(True),
                    new.read_text(encoding="utf-8").splitlines(True)))[:18])
                raise RuntimeError(f"{name}: generated C differs\n{difference}")
        for module, value in (("alpha", 1), ("beta", 2)):
            path = root / module / "main.meo"
            path.parent.mkdir()
            path.write_text(f"module {module}; public int64 parseInt64() {{ return {value}; }}",
                            encoding="utf-8")
        module_source = root / "app/main.meo"
        module_source.parent.mkdir()
        module_source.write_text(
            'module app; import alpha as a; import beta as b; '
            'void main() { a.parseInt64(); b.parseInt64(); "3".parseInt64(); }',
            encoding="utf-8")
        for compiler, output in ((reference, old), (candidate, new)):
            install(compiler)
            result = emit(shared, module_source, output)
            if result.returncode:
                raise RuntimeError(f"same-name packages: {result.stderr}")
        if old.read_bytes() != new.read_bytes():
            raise RuntimeError("same-name packages: generated C differs")
        count = 0
        for call, _ in invalid_calls():
            source.write_text("void main() {\n    string textValue2 = \"\"; own Map<int64,string> inputs = new Map<int64,string>();\n    " + call + ";\n}",
                              encoding="utf-8")
            install(reference)
            before = emit(shared, source, old)
            install(candidate)
            after = emit(shared, source, new)
            if before.returncode != 1 or after.returncode != 1 or before.stderr != after.stderr:
                raise RuntimeError(f"{call}: diagnostics differ\n{before.stderr}\n{after.stderr}")
            count += 1
        print(f"PASS {len(programs) + 1} byte-identical C programs and {count} exact diagnostics")


if __name__ == "__main__":
    main()
