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
extern "C" struct Words { cstring textValue2 as "text"; }
extern "C" cstring text_pointer();
extern "C" c_int accepts_text(cstring textValue2);
extern "C" c_int check(c_in Words wordValue, bool presentValue);
extern "C" c_int mutate(c_inout Words wordValue, c_in Words aliasValue, c_inout Words again);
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
    Words defaultValue;
    Words wordValue = Words(null);
    print(defaultValue.textValue2 == null);
    print(wordValue.textValue2 == null);
    unsafe {
        print(accepts_text("h"));
        print(check(wordValue, false));
        NativeConstPtr pointerValue = text_pointer();
        wordValue = Words(pointerValue);
        print(check(wordValue, true));
        NativeConstPtr readValue = wordValue.textValue2;
        print(readValue == pointerValue);
        // The provider guarantees six readable bytes, including the terminator.
        print(wordValue.textValue2.copyUtf8Z(6) == "hello");
        wordValue.textValue2 = null;
        print(check(wordValue, false));
        wordValue.textValue2 = pointerValue;
        print(check(wordValue, true));
        print(mutate(wordValue, wordValue, wordValue));
        print(wordValue.textValue2.copyUtf8Z(6) == "hello");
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
        source.write_text(DECL.replace("cstring textValue2", "NativeConstPtr textValue2") +
                          "void main() {}", encoding="utf-8")
        header.write_text(HEADER, encoding="utf-8")
        run(*command, success=False, contains="C header signature validation failed")
        if generated.read_text(encoding="utf-8") != "preserved":
            raise RuntimeError("invalid reverse pointer type modified output")
        header.write_text(HEADER, encoding="utf-8")
        cases = [
            (DECL.replace("cstring textValue2", "cstring? textValue2") + "void main() {}",
             "C struct fields cannot be nullable"),
            ('class Ordinary { cstring textValue2; } void main() {}', "cstring"),
            ('class Ordinary { cstring textValue2; } void main() {}', "unknown"),
            (DECL + 'void main() { Words w = Words(null); w.textValue2.copyUtf8Z(6); }',
             "requires an unsafe block"),
            (DECL + 'void main() { Words w = Words(null); NativePtr p = w.textValue2; }',
             "expected NativePtr, got NativeConstPtr"),
            (DECL + 'void main() { Words w = Words("hello"); }',
             "expected NativeConstPtr"),
        ]
        for program, diagnostic in cases:
            source.write_text(program, encoding="utf-8")
            run(*command, success=False, contains=diagnostic)
        print("PASS native struct cstring fields")


if __name__ == "__main__":
    main()
