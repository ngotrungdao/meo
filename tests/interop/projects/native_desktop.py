"""Check a live Meo framebuffer against the headless run, then acknowledge close."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import os
import shutil
import subprocess
import sys
from threading import Timer

from tests.interop.bindings.native_author_tests import require
from tests.interop.providers.native_analysis_tests import _server, _update, test_uri
from tests.interop.bindings.native_generation_tests import put, run, tree

FIXTURE = TESTS / "interop/projects/native_desktop"


def desktop(exe, app, root, pixels, width, height, frame):
    # The release executable keeps its resources alive through presentation.
    if sys.platform == "darwin":
        viewer = root / "viewer"
        run("/usr/bin/clang", "-fobjc-arc", "-framework", "AppKit", FIXTURE / "desktop.m",
            "-o", viewer, cwd=root)
        command, backend = [viewer], "AppKit"
    else:
        command = [sys.executable, "-B", FIXTURE / "desktop.py"]
        backend = "Tk" if os.name == "nt" else "X11"
    with subprocess.Popen([exe, "desktop"], cwd=app, text=True, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE) as child:
        watchdog = Timer(40, child.kill)
        watchdog.start()
        try:
            data = "".join(child.stdout.readline() for _ in range(height + 3))
            rgb = frame(data, pending=True)
            require(rgb == pixels and child.poll() is None, "desktop frame changed")
            (root / "pixels.rgb").write_bytes(rgb)
            result = subprocess.run([*command, root / "pixels.rgb", str(width), str(height)], cwd=root, capture_output=True,
                                    timeout=25, text=True)
            require(result.returncode == 0 and result.stdout.strip() == "displayed", result)
            out, err = child.communicate("displayed\n", timeout=10)
            require(child.returncode == 0 and out.strip() == "1" and not err, (out[-120:], err))
        finally:
            watchdog.cancel()
            watchdog.join()
            if child.poll() is None:
                child.communicate("", timeout=10)
    print("PASS", backend, "desktop presentation, acknowledgement and shutdown", flush=True)
    return backend


def consumer(p, package, main, frame):
    root, compiler = p.root, p.compiler
    clean = root / "clean"
    clean.mkdir()
    shutil.copytree(package, clean / p.module)
    run(compiler, "create", "cli", "consumer", cwd=clean)
    app = clean / "consumer"
    manifest = app / "meo.toml"
    put(manifest, manifest.read_text() + f'\n[dependencies]\n{p.module}={{path="../{p.module}"}}\n')
    put(app / "src/consumer/main.meo", main)
    before = tree(clean)
    run(compiler, "check", cwd=app)
    with _server(compiler, app, dict(os.environ)) as client:
        uri = test_uri(app / "src/consumer/main.meo")
        errors = _update(client, uri, 1, main)
        require(not errors and not _update(client, uri, 1, None), errors)
    require(tree(clean) == before, "analysis changed the consumer")
    run(compiler, "build", cwd=app)
    pixels = frame(run(compiler, "run", cwd=app))
    return app, pixels
