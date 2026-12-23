"""Inspect the actual PE imports of standalone, packaged and exported code."""
import argparse
from pathlib import Path
import struct
import subprocess
import tempfile


def pe_imports(path):
    data = path.read_bytes()
    u16 = lambda offset: struct.unpack_from("<H", data, offset)[0]
    u32 = lambda offset: struct.unpack_from("<I", data, offset)[0]
    pe = u32(0x3c)
    if data[pe:pe + 4] != b"PE\0\0" or u16(pe + 24) != 0x20b:
        raise RuntimeError("Expected a 64-bit PE image")
    sections = pe + 24 + u16(pe + 20)
    count = u16(pe + 6)

    def offset(rva):
        for i in range(count):
            section = sections + i * 40
            start, size, raw = u32(section + 12), u32(section + 16), u32(section + 20)
            if start <= rva < start + size:
                return raw + rva - start
        raise RuntimeError(f"Unmapped PE RVA: {rva}")

    directory = u32(pe + 24 + 120)
    names = set()
    if directory:
        entry = offset(directory)
        while u32(entry + 12):
            start = offset(u32(entry + 12))
            names.add(data[start:data.index(b"\0", start)].lower())
            entry += 20
    return names


def check(root, compiler):
    for name, imports, body, network in [
        ("empty", "", "", False),
        ("consoleapp", "import std.console as io;", 'io.write("ok");', False),
        ("unused", "import std.net as net;", "", False),
        ("listener", "import std.net as net;",
         'net.TcpListener s_server = net.listen("127.0.0.1", 0); s_server.close();', True),
    ]:
        project = root / name
        folder = project / "src" / name
        folder.mkdir(parents=True)
        manifest = project / "vo4.toml"
        source = folder / "main.vo4"
        prefix = f"module {name}; {imports} "
        for kind in ("direct", "application", "library"):
            code = ('export "C" int64 checkValue() { ' + body + ' return 42; }'
                    if kind == "library" else "void main() { " + body + " }")
            source.write_text(prefix + code)
            if kind == "direct":
                subprocess.run([compiler, source], cwd=project, check=True)
                image = source.with_suffix(".exe")
            else:
                manifest.write_text(f'[package]\nname="{name}"\nkind="{kind}"\n')
                result = subprocess.run([compiler, "build"], cwd=project, text=True, capture_output=True)
                if kind == "library" and network:
                    assert result.returncode == 1 and "require an executable scheduler" in result.stderr, result
                    print("PASS readiness rejected in library")
                    continue
                assert result.returncode == 0, result.stderr
                image = Path(result.stdout.strip())
                if kind == "library":
                    image, = image.rglob("*.dll")
            imports_pe = pe_imports(image)
            assert (b"ws2_32.dll" in imports_pe) == network, (image, imports_pe)
            if kind != "library":
                subprocess.run([image], cwd=project, check=True, capture_output=True, timeout=10)
            print("PASS", name, kind, "Winsock import", network, flush=True)


    # A synchronous native DLL can require sockets without a Vo4 scheduler.
    project = root / "socketlib"
    folder = project / "src/socketlib"
    folder.mkdir(parents=True)
    (project / "vo4.toml").write_text(
        '[package]\nname="socketlib"\nkind="library"\n[native]\nsource="adapter.h"\n')
    (project / "adapter.h").write_text(
        '#include <winsock2.h>\nstatic int64_t socket_error(void) { return WSAGetLastError(); }\n')
    (folder / "lib.vo4").write_text('module socketlib; extern "C" int64 socket_error(); '
                                    'export "C" int64 lastError() { unsafe { return socket_error(); } }')
    bundle = Path(subprocess.check_output([compiler, "build"], cwd=project, text=True).strip())
    dll, = bundle.rglob("*.dll")
    assert b"ws2_32.dll" in pe_imports(dll)
    print("PASS synchronous native library Winsock import")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        check(Path(directory), args.compiler.resolve())
