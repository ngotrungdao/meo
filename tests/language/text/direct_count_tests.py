"""Verify the Meo implementation controls both call forms and native selection."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import shutil
import subprocess
import tempfile

from tests.stdlib.packages.package_independence_tests import package, run
from tests.support.test_support import sweep_utf8_allocations


def check(root, installed, cc, sanitize):
    compiler = Path(shutil.copy2(installed, root))
    library = root / "stdlib"
    shutil.copytree(installed.parent / "stdlib", library)
    wrapper = library / "text/src/text/search.meo"
    original = wrapper.read_text()
    source, output, exe = root / "probe.meo", root / "program.c", root / "probe.exe"

    harness = (TESTS / "memory/allocations/providers/allocation_probe.c")
    shutil.copy2(harness, root / "probe.c")

    def probe(program, symbol):
        source.write_text(program, encoding="utf-8")
        run(root, compiler, "--emit-c", source, output)
        code = output.read_text(encoding="utf-8")
        assert ("meo_text_count(" in code) == (symbol == "meo_text_count")
        assert not symbol or symbol + "(" in code
        flags = ["-fsanitize=address", "-g"] if sanitize else []
        if "OutOfMemoryException" in program:
            flags.append("-O2")
        run(root, cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
            *flags, root / "probe.c", "-lm", "-o", exe)
        print(symbol, len(code.encode()), exe.stat().st_size, subprocess.check_output([exe, "count"], text=True, stderr=subprocess.STDOUT).strip())

        if "failPart" in program:
            sweep_utf8_allocations(exe, root, "count temporaries")

    both = '''import std.text as t;
exception Wrong {}
void main() {
    string s = "é".repeat(4);
    if (s.count("éé") != 2 || t.count(s, "éé") != 2) { throw Wrong(); }
}'''
    probe('''exception Wrong {}
void main() {
    if ("".count("") != 1 || "é猫".count("") != 3 ||
        "aaa".count("aa") != 1 || !"abc".contains("a")) { throw Wrong(); }
}''', "meo_text_count")
    probe(both, "meo_text_count")
    # Force a runtime failure after native entry, while the temporary input
    # and wrapper frame are both live. The next call must still succeed.
    operations = library / "text/native/operations.h"
    saved = operations.read_bytes()
    head = b"meo_text_count(MeoTextSpan text, MeoTextSpan part) {"
    assert saved.count(head) == 1
    operations.write_bytes(saved.replace(head, head + b"""
    if (text.length == 120) {
        if (!meo_exception_frames || !meo_exception_frames->function ||
            strcmp(meo_exception_frames->function->name, "count") ||
            !meo_exception_frames->line || *meo_exception_frames->line <= 0) abort();
        meo_text_fail(NULL);
    }"""))
    probe("""exception Wrong {}
void main() {
    bool caught = false;
    try { "abc".repeat(40).count("a"); }
    catch (OutOfMemoryException errorValue) { caught = true; }
    if (!caught || "aba".count("a") != 2) { throw Wrong(); }
}""", "meo_text_count")
    operations.write_bytes(saved)
    probe('''import std.text as t;
import std.native;
exception Wrong {}
exception Failed {}
string failPart() { throw Failed(); }
class Order {
    int64 callsValue;
    string next() {
        this?.callsValue = this?.callsValue + 1;
        if ((this?.callsValue ?? 0) == 1) { return "abab"; }
        return "ab";
    }
}
void main() {
    own NativeBuffer dataOwner = new NativeBuffer(3);
    weak NativeBuffer dataView = dataOwner;
    dataOwner[0] = 97; dataOwner[1] = 0; dataOwner[2] = 97;
    string textValue2 = t.decodeUtf8(dataView, 0, 3);
    if (textValue2.count(t.decodeUtf8(dataView, 1, 1)) != 1 ||
        t.count(textValue2, "a") != 2) { throw Wrong(); }
    own Order orderOwner = new Order();
    if (orderOwner.next().count(orderOwner.next()) != 2 || orderOwner.callsValue != 2) { throw Wrong(); }
    try { "abc".repeat(40).count(failPart()); }
    catch (Failed errorValue) { return; }
    throw Wrong();
}''', "meo_text_count")
    probe('int64 dead() { return "a".count(""); } void main() {}', None)
    wrapper.write_text(original.split("extern")[0] + "public int64 count(string receiverValue, "
                       "string partValue) { return 123; }")
    probe(both.replace("!= 2", "!= 123"), None)
    wrapper.write_text(original.replace("meo_text_count(receiverValue, partValue)",
                                        "meo_text_count(receiverValue, true)"))
    source.write_text(both, encoding="utf-8")
    run(root, compiler, "--emit-c", source, output, error="expected string")
    wrapper.write_text(original)
    for path in (wrapper, library / "text/native/operations.h", library / "text/meo.toml"):
        path.write_text(path.read_text(encoding="utf-8").replace("meo_text_count", "sampleCount"),
                        encoding="utf-8")
    probe(both, "sampleCount")

    dep = package(root, "views", '''extern "C" int64 sampleBytes(c_in string s);
public int64 size(string s) { unsafe { return sampleBytes(s); } }''')
    with (dep / "meo.toml").open("a") as manifest:
        manifest.write('[native]\nsource="views.h"\n')
    (dep / "views.h").write_text(
        "static int64_t sampleBytes(struct meo_utf8_view s) { return s.length; }\n")
    app = package(root, "client", '''import views as v;
exception Wrong {}
void main() { if (v.size("é猫") != 5) { throw Wrong(); } }''', ["views"], "application")
    run(app, installed, "update")
    run(app, run(app, installed, "build", "--locked"))
    print("PASS direct count and independent UTF-8 package")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--cc", required=True, type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        check(Path(directory), args.compiler.resolve(), args.cc.resolve(), args.sanitize)
