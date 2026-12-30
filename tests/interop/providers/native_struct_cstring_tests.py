#!/usr/bin/env python3
"""Verify borrowed const char pointer fields and exact header validation."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import os
import subprocess
import tempfile

from tests.support.test_support import build_windows_executable


DECL = "import std.console { print }; " + '''\
extern "C" struct Words { cstring v_text as "text"; }
extern "C" cstring text_pointer();
extern "C" c_int accepts_text(cstring v_text);
extern "C" c_int check(c_in Words v_word, bool v_present);
extern "C" c_int mutate(c_inout Words v_word, c_in Words v_alias, c_inout Words v_again);
'''
HEADER = '''\
struct Words { const char *text; };
const char *text_pointer(void);
int accepts_text(const char *);
int check(const struct Words *, _Bool);
int mutate(struct Words *, const struct Words *, struct Words *);
'''
PROVIDER = '''\
#include "api.h"
static const char text[] = "hello";
const char *text_pointer(void) { return text; }
int accepts_text(const char *p) { return p && p[0] == 'h' && p[1] == 0; }
int check(const struct Words *p, _Bool present) {
    return p->text == (present ? text : 0);
}
int mutate(struct Words *p, const struct Words *alias, struct Words *again) {
    if (p != alias || p != again) return 0;
    p->text = 0;
    if (alias->text != 0) return 0;
    again->text = text;
    return alias->text == text;
}
'''
BODY = '''\
void main() {
    Words v_default;
    Words v_word = Words(null);
    print(v_default.v_text == null);
    print(v_word.v_text == null);
    unsafe {
        print(accepts_text("h"));
        print(check(v_word, false));
        NativeConstPtr v_pointer = text_pointer();
        v_word = Words(v_pointer);
        print(check(v_word, true));
        NativeConstPtr v_read = v_word.v_text;
        print(v_read == v_pointer);
        // The provider guarantees six readable bytes, including the terminator.
        print(v_word.v_text.copyUtf8Z(6) == "hello");
        v_word.v_text = null;
        print(check(v_word, false));
        v_word.v_text = v_pointer;
        print(check(v_word, true));
        print(mutate(v_word, v_word, v_word));
        print(v_word.v_text.copyUtf8Z(6) == "hello");
    }
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-native-struct-cstring-") as directory:
        root = Path(directory)
        source, header, generated = root / "program.meo", root / "api.h", root / "program.c"
        provider = root / "provider.c"
        executable = root / ("program.exe" if os.name == "nt" else "program")
        temp = root / "tmp"
        temp.mkdir()
        env = dict(os.environ, TMP=str(temp), TEMP=str(temp), TMPDIR=str(temp))

        def run(*command, success=True, contains=None):
            result = subprocess.run([str(x) for x in command], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=120)
            text = result.stdout + result.stderr
            if result.returncode != (0 if success else 1) or (contains and contains not in text):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{text}")
            if list(temp.iterdir()):
                raise RuntimeError(f"temporary files left behind: {list(temp.iterdir())}")
            return result.stdout.splitlines()

        source.write_text(DECL + BODY, encoding="utf-8")
        header.write_text(HEADER, encoding="utf-8")
        provider.write_text(PROVIDER, encoding="utf-8")
        command = [compiler, "--emit-c", "--c-header", header, source, generated]
        run(*command)
        if os.name == "nt":
            build_windows_executable(compiler, executable, [generated, provider], root,
                                     include_dirs=[root], extra_flags=["-Werror"])
        else:
            run(cc, "-std=c99", "-Werror", "-I", root, "-o", executable, generated, provider, "-lm")
        expected = ["true", "true", "1", "1", "1", "true", "true", "1", "1", "1", "true"]
        if run(executable) != expected:
            raise RuntimeError("borrowed cstring field roundtrip or aliasing failed")

        for wrong in ("char *", "const void *", "void *", "const unsigned char *"):
            header.write_text(HEADER.replace("const char *text;", f"{wrong}text;"), encoding="utf-8")
            generated.write_text("preserved", encoding="utf-8")
            run(*command, success=False, contains="C header signature validation failed")
            if generated.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError("invalid header modified output")
        # A const char pointer is equally invalid for a declared const void pointer.
        source.write_text(DECL.replace("cstring v_text", "NativeConstPtr v_text") +
                          "void main() {}", encoding="utf-8")
        header.write_text(HEADER, encoding="utf-8")
        run(*command, success=False, contains="C header signature validation failed")
        if generated.read_text(encoding="utf-8") != "preserved":
            raise RuntimeError("invalid reverse pointer type modified output")
        header.write_text(HEADER, encoding="utf-8")
        cases = [
            (DECL.replace("cstring v_text", "cstring? v_text") + "void main() {}",
             "C struct fields cannot be nullable"),
            ('class Ordinary { cstring v_text; } void main() {}', "cstring"),
            ('class Ordinary { cstring v_text; } void main() {}', "unknown"),
            (DECL + 'void main() { Words v_w = Words(null); v_w.v_text.copyUtf8Z(6); }',
             "requires an unsafe block"),
            (DECL + 'void main() { Words v_w = Words(null); NativePtr v_p = v_w.v_text; }',
             "expected NativePtr, got NativeConstPtr"),
            (DECL + 'void main() { Words v_w = Words("hello"); }',
             "expected NativeConstPtr"),
        ]
        for program, diagnostic in cases:
            source.write_text(program, encoding="utf-8")
            run(*command, success=False, contains=diagnostic)
        print("PASS native struct cstring fields")


if __name__ == "__main__":
    main()
