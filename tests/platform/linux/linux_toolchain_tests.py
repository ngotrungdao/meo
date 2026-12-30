"""Check the extracted Linux Clang wrapper with no developer tools on PATH."""
from pathlib import Path
import subprocess
import tempfile


def check_linux_toolchain(compiler, work, isolated):
    clang = compiler.parent / "llvm/bin/clang"
    with tempfile.TemporaryDirectory(prefix="native phases ", dir=work) as path:
        folder = Path(path)

        def cc(*args, reject=False):
            result = subprocess.run([clang, *args], cwd=folder, env=isolated, timeout=120,
                                    stdin=subprocess.DEVNULL, capture_output=True)
            if reject != (result.returncode != 0):
                raise RuntimeError(f"unexpected bundled Clang result: {result}")
            return result.stderr

        (folder / "add.h").write_text(
            "#ifdef CHECK_WARNING\nstatic inline void test(void) { int unused_native_value; }\n#endif\n"
            "#include <stdint.h>\nint32_t simple_add(int32_t, int32_t);\n", encoding="ascii")
        (folder / "add.c").write_text(
            '#include "add.h"\nint32_t simple_add(int32_t a, int32_t b) { return a + b; }\n',
            encoding="ascii")
        (folder / "main.c").write_text(
            '#include "add.h"\nint main(void) { return simple_add(4, 5) != 9; }\n',
            encoding="ascii")

        # Match the real validator, including an input without a C extension.
        (folder / "check").write_text(
            '#include "add.h"\nint32_t (*checked)(int32_t, int32_t) = simple_add;\n',
            encoding="ascii")
        check = ("-std=c99", "-c", "-x", "c", "check", "-o", "check.o")
        cc("-Werror", *check)
        warn = ("-DCHECK_WARNING", "-Wunused-variable", *check)
        warning = cc(*warn)
        error = cc("-Werror", *warn, reject=True)
        for diagnostic, severity in ((warning, b"warning:"), (error, b"error:")):
            if not all(part in diagnostic for part in (b"add.h:2:", severity, b"unused_native_value")):
                raise RuntimeError(f"missing native warning or its location: {diagnostic!r}")

        cc("-Werror", "-fPIC", "-c", "add.c", "-o", "add.o")
        cc("-Werror", "-fuse-ld=lld", "-r", "add.o", "-o", "partial.o")
        cc("-Werror", "-fuse-ld=lld", "-shared", "partial.o", "-o", "libadd.so")
        cc("-Werror", "-fuse-ld=lld", "main.c", "-L.", "-ladd", "-Wl,-rpath,$ORIGIN",
           "-o", "app")
        subprocess.run([folder / "app"], cwd=folder, env=isolated, timeout=30, check=True)
    print("PASS Linux strict C warnings, object, partial, shared and executable links", flush=True)
