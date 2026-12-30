"""Exercise runtime owner operations without running native calls."""
import argparse
from pathlib import Path
import subprocess
import tempfile


CASES = {
    "NativeBuffer": "NativeBuffer s_item = new NativeBuffer(1);",
    "NativeView": """NativeBuffer s_bytes = new NativeBuffer(1);
        NativeView s_item = new NativeView(s_bytes, 0, 1);""",
    "NativeResource": "NativeResource s_item = new NativeResource(acquire(), release);",
    "NativeCallback": "NativeCallback s_item = new NativeCallback(subscribe, unsubscribe, receive);",
    "ChildProcess": """List<string> s_args = new List<string>();
List<string> w_args = s_args;
        cli.ChildProcess s_item = new cli.ChildProcess("unused", w_args);""",
    "TcpListener": 'net.TcpListener s_item = net.listen("127.0.0.1", 0);',
    "TcpStream": 'net.TcpStream s_item = net.connectAsync("127.0.0.1", 80);',
}

PRELUDE = """module owner_operations;
import std.net as net;
import std.process as cli;

"""
NATIVE = """extern "C" NativePtr acquire();
extern "C" void release(NativePtr v_handle);
extern "C" NativePtr subscribe(c_callback_int64 v_post, NativePtr v_context, c_callback_done v_done);
extern "C" void unsubscribe(NativePtr v_handle);
void receive(int64 v_value) {}

"""
MAIN = """void main() {
    unsafe {
"""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-operations-") as directory:
        root = Path(directory) / "owner_operations"
        root.mkdir()
        source = root / "main.meo"
        header = root / "api.h"
        header.write_text("""#include <stdint.h>
void *acquire(void);
void release(void *);
void *subscribe(int (*)(void *, int64_t), void *, void (*)(void *));
void unsubscribe(void *);
""")
        for name, declaration in CASES.items():
            native = name in ("NativeResource", "NativeCallback")
            prelude = PRELUDE + (NATIVE if native else "") + MAIN
            flags = ["--c-header", header] if native else []
            index_error = None if name in ("NativeBuffer", "NativeView") else f"{name} does not support indexing"
            method_error = (f"{name} supports only" if name in ("NativeBuffer", "NativeView")
                            else f"unknown {name} method")
            iteration_error = f"{name} iteration is not supported"
            if name == "ChildProcess":
                index_error = "user-defined indexing requires an explicit indexed clause"
                method_error = "class 'ChildProcess' has no method"
                iteration_error = "explicit iterates clause"
            for i, (operation, error) in enumerate([
                ("", None),
                ("int64 v_indexed = s_item[0];", index_error),
                ("s_item[0] = 1;", index_error),
                ("s_item.add(1);", method_error),
                ("for (int64 v_item in s_item) {}", iteration_error),
            ]):
                source.write_text(prelude + "        " + declaration + "\n        " + operation + "\n    }\n}\n")
                output = root / f"{name}-{i}.c"
                result = subprocess.run([compiler, "--emit-c", *flags, source, output], cwd=root,
                                        capture_output=True, text=True, timeout=60)
                if (result.returncode != int(error is not None) or output.exists() != (error is None)
                        or (error and error not in result.stderr)):
                    raise RuntimeError(f"{name} {operation}: expected {error}, got {result.stderr}")
            print(f"PASS {name} construction, indexing, methods and iteration")


if __name__ == "__main__":
    main()
