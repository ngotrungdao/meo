"""Offline, host-local LVGL author build. The consumer gets a regular static library."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import json
import os
from pathlib import Path, PurePosixPath
import shutil
import subprocess
import sys
import tarfile

from tests.interop.bindings.native_author_tests import require
from tests.interop.projects.native_discovery_inputs import digest
from tests.interop.bindings.native_generation_tests import ROOT, put

HERE = Path(__file__).resolve().parent
RECORD = ROOT / "tests/baselines/native"
PIN = json.loads((RECORD / "windows-headers.json").read_bytes())["packages"]["lv"]
FLAGS = ["-std=c99", "-DLV_CONF_SKIP=1", "-DLV_MEM_SIZE=524288"]
SANITIZE = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
# Default software renderer, default theme and Montserrat 14. No host or GPU drivers.
UNITS = (
    "lv_init.c", "core/*.c", "display/*.c", "draw/*.c", "draw/convert/*.c", "draw/sw/*.c",
    "draw/sw/blend/*.c", "draw/snapshot/*.c", "font/lv_font.c", "font/lv_font_montserrat_14.c",
    "font/fmt_txt/*.c", "fs/lv_fs.c", "image/lv_bin_decoder.c", "image/lv_image_decoder.c",
    "indev/*.c", "layouts/**/*.c", "logging/*.c", "misc/**/*.c", "osal/lv_os.c",
    "osal/lv_os_none.c", "stdlib/lv_mem.c", "stdlib/builtin/*.c", "themes/**/*.c", "tick/*.c",
    "widgets/**/*.c",
)


def extract(archive, dest):
    require(digest(archive) == PIN["input_sha256"], "expected the pinned LVGL v9.6.1 source archive")
    with tarfile.open(archive, "r|gz") as tar:
        for entry in tar:
            if not entry.isfile():
                continue
            rel = PurePosixPath(entry.name).relative_to("lvgl-9.6.1")
            require(".." not in rel.parts and "\\" not in entry.name and ":" not in entry.name, entry.name)
            if rel.parts[0] not in ("src", "include", "lvgl.h", "lv_version.h", "LICENCE.txt"):
                continue
            if rel.suffix not in (".c", ".h", ".inc", ".txt"):
                continue
            target = dest / rel
            target.parent.mkdir(exist_ok=True, parents=True)
            with tar.extractfile(entry) as stream, target.open("xb") as out:
                shutil.copyfileobj(stream, out)


def invoke(args, folder):
    result = subprocess.run(args, cwd=folder, timeout=240, text=True, capture_output=True)
    if result.returncode:
        raise RuntimeError((args[0], result.returncode, result.stderr[:2500]))


def tools(compiler, sanitized):
    clang = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
    ar = clang.parent / "llvm-ar.exe" if os.name == "nt" else Path("/usr/bin/ar")
    cmd = [clang]
    if os.name == "nt":
        cmd += ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                "--sysroot=" + str(compiler.parent / "mingw")]
    if sanitized:
        require(os.name != "nt", "sanitizers require POSIX Clang")
        cmd = ["/usr/bin/clang", *SANITIZE]
    return [*cmd, *FLAGS], ar


def pack(ar, archive, objects, folder):
    # Only fresh objects from this recipe are eligible. Mirror the offline
    # bitcode tool's treatment of the non-ABI timestamp in AMD64 COFF.
    if os.name == "nt":
        for obj in objects:
            with obj.open("r+b") as stream:
                header = stream.read(20)
                require(len(header) == 20 and header[:2] == b"\x64\x86", "expected AMD64 COFF")
                if any(header[4:8]):
                    stream.seek(4)
                    stream.write(bytes(4))
    invoke([ar, "rcs", archive, *(p.name for p in objects)], folder)


def build(compiler, vendor, folder, sanitized=False):
    cc, ar = tools(compiler, sanitized)
    folder.mkdir()
    paths = sorted(path for pattern in UNITS for path in (vendor / "src").glob(pattern))
    require(len(paths) == len({p.stem for p in paths}), "duplicate archive member")
    memory = vendor / "src/stdlib/builtin/lv_mem_core_builtin.c"
    paths.remove(memory)
    # Compile the vendor unedited. Keep the three allocator entry points visible
    # to the ledger, including the very last release made inside lv_deinit.
    names = ["-Dlv_" + f + "_core=tree_" + f for f in ("malloc", "realloc", "free")]
    invoke([*cc, *names, "-c", memory], folder)
    for index in range(0, len(paths), 48):
        invoke([*cc, "-c", *paths[index:index+48]], folder)
    objects = sorted([*folder.glob("*.o"), *folder.glob("*.obj")])
    require(len(objects) == len(paths) + 1, "incomplete vendor build")
    pack(ar, "vendor.a", objects, folder)
    print("PASS", len(objects), "LVGL units", "sanitized" if sanitized else "installed Clang", flush=True)
    return len(objects)
