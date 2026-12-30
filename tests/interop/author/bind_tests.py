"""Phase 21 differential runner. Select both author binaries explicitly."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import struct
import sys
import tempfile
import time
from statistics import median

from tests.stdlib.packages.installed_packages_baseline import COMMANDS, LEDGER, handles, peak_bytes
from tests.interop.bindings.native_bind_tests import SAMPLES, control, isolated, require

ROOT = TESTS.parent


def digest(data):
    return hashlib.sha256(data).hexdigest()


def fingerprint(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def compact(value):
    return json.dumps(value, sort_keys=True, separators=(",", ":")).encode()


def fingerprints(compiler, author, generated, inputs):
    expected = json.loads(json.loads((generated / "samples.inc").read_bytes()))
    pins = {}
    for name, path in SAMPLES.items():
        pins[name] = fingerprint(inputs / path)
        require(pins[name] == expected[name]["sha256"], name)
    install = compiler.parent
    tools = [compiler, *(install / "llvm/bin" / n for n in
             ("clang" + compiler.suffix, "clang.real", "ld.lld", "ld.lld.exe"))]
    sources = [*ROOT.glob("tools/bind/*.cpp"), *ROOT.glob("tools/bind/*.hpp"),
               *ROOT.glob("tools/bind/*.py"), ROOT / "scripts/build_bind.py",
               *ROOT.glob("scripts/native*.py"), *ROOT.glob("scripts/native*.in"),
               *ROOT.glob("driver/common/json.[ch]"), *ROOT.glob("third_party/tomlc17/tomlc17.[ch]")]
    return dict(inputs=pins, reference=fingerprint(author),
                generated={n: fingerprint(generated / (n + ".inc")) for n in ("rules", "paths", "samples")},
                tools={p.name: fingerprint(p) for p in tools if p.is_file()},
                sources={p.relative_to(ROOT).as_posix(): fingerprint(p) for p in sources},
                packages={p.relative_to(install).as_posix(): fingerprint(p)
                          for p in sorted((install / "stdlib").rglob("*")) if p.is_file()})


def consumer_image(data):
    if sys.platform == "win32":
        return pe_image(data)
    if sys.platform != "linux":
        return data
    require(data[:6] == b"\x7fELF\x02\x01", "expected ELF64 little endian")
    start = struct.unpack_from("<Q", data, 40)[0]
    stride, count, names = struct.unpack_from("<HHH", data, 58)
    require(stride == 64 and names < count, "ELF section table")
    sections = [struct.unpack_from("<IIQQQQIIQQ", data, start+i*stride) for i in range(count)]
    labels = sections[names][4]
    result = bytearray(data)
    for section in sections:
        label = data[labels+section[0]:].split(b"\0", 1)[0]
        offset, size = section[4:6]
        if label == b".note.gnu.build-id":
            require(section[1] == 7 and size == 36 and
                    data[offset:offset+16] == struct.pack("<III4s", 4, 20, 3, b"GNU\0")
                    and any(data[offset+16:offset+36]), "GNU build ID")
            result[offset+16:offset+36] = bytes(20)
        if label == b".symtab":
            strings = sections[section[6]]
            require(section[9] == 24 and strings[1] == 3, "ELF symbol table")
            for pos in range(offset, offset+size, 24):
                index, kind, visibility, owner = struct.unpack_from("<IBBH", data, pos)
                if (kind, visibility, owner) != (4, 0, 0xfff1):
                    continue
                at = strings[4] + index
                if re.fullmatch(rb"\.meo-c-[A-Za-z0-9]{6}\.c\x00", data[at:at+16]):
                    result[at+7:at+13] = b"XXXXXX"
    return bytes(result)


def pe_image(data):
    # LLD records the same build time in the COFF and debug directories.
    # Only canonicalize those linked timestamps in the driver-built consumer.
    pe, = struct.unpack_from("<I", data, 60)
    require(data[:2] == b"MZ" and data[pe:pe+4] == b"PE\0\0", "PE signature")
    opt = pe + 24
    require(data[opt:opt+2] == b"\x0b\x02", "expected PE32+")
    rva, size = struct.unpack_from("<II", data, opt+112+6*8)
    sections, = struct.unpack_from("<H", data, pe+6)
    start = opt + struct.unpack_from("<H", data, pe+20)[0]
    stamp = data[pe+8:pe+12]
    result = bytearray(data)
    for at in range(start, start+40*sections, 40):
        base, length, offset = struct.unpack_from("<III", data, at+12)
        if base <= rva and rva+size <= base+length:
            require(size == 28, "unexpected debug directory")
            pos = offset+rva-base+4
            require(data[pos:pos+4] == stamp, "debug timestamp mismatch")
            result[pos:pos+4] = result[pe+8:pe+12] = bytes(4)
            return result
    raise ValueError("missing debug directory")


def check_record(left, right):
    for record in (left, right):
        require(record["ledger"] in (LEDGER, b"final 0"), "incomplete cleanup")
    for key in ("args", "cwd", "env", "exit", "stdout", "stderr", "tree"):
        if left[key] != right[key]:
            if key == "tree":
                changed = sorted(k for k in left[key].keys() | right[key].keys()
                                 if left[key].get(k) != right[key].get(k))
                raise ValueError((left["args"], key, changed[:12]))
            raise ValueError((left["args"], key, str(left[key])[:240], str(right[key])[:240]))


def controls():
    record = dict(args=[], env={}, cwd=".", exit=1, stdout=b"", stderr=b"error\n"+LEDGER,
                  ledger=LEDGER, tree={"answer.meo": digest(b"42"), "receipt.json": digest(b"current")})
    for patch in [dict(tree={**record["tree"], k: digest(b"changed")})
                  for k in ("answer.meo", "receipt.json", "extra")] + [
                      dict(stderr=LEDGER), dict(ledger=LEDGER.replace(b"tables=0", b"tables=1"))]:
        try:
            check_record(record, {**record, **patch})
        except (ValueError, RuntimeError, AssertionError):
            continue
        raise AssertionError(patch)


class Trace:
    def __init__(self, binary, compiler, work, plain=False):
        self.plain = plain
        self.binary = binary
        self.compiler = compiler
        self.work = work
        self.author = fingerprint(binary)
        self.rows = []
        self.releases = {}
        self.ids = {}
        self.disk = 0

    def document(self, name, data):
        # Recompute each identity from unmodified input before substitution.
        doc = json.loads(data)
        report = doc.get("report", doc)
        if "tools" in report and "inspection" in report and name != "changed.json":
            require(report["tools"]["meo-bind"] == self.author, name)
            raw = dict(report)
            actual = raw.pop("inspection")
            require(digest(compact(raw)) == actual, ("inspection", name))
            raw["tools"] = dict(raw["tools"], **{"meo-bind": "$AUTHOR"})
            self.ids[actual] = digest(compact(raw))
            require(report["tools"]["meo-bind"] == self.author, name)
        if name == "approved.json":
            raw = dict(doc)
            actual = raw.pop("review_id")
            require(digest(compact(raw)) == actual, ("review", name))
            self.ids[actual] = digest(self.rewrite(raw, compact(raw)))
        return self.rewrite(doc, data)

    def rewrite(self, doc, data):
        # Only edit the exact JSON members, keeping all surrounding bytes.
        def visit(obj, path=()):
            nonlocal data
            for key, value in obj.items():
                field = path + (key,)
                if field in (("tools", "meo-bind"), ("report", "tools", "meo-bind")):
                    replacement = "$AUTHOR" if value == self.author else None
                elif field in (("inspection",), ("report", "inspection"), ("decisions", "inspection"),
                               ("review_id",), ("review",)):
                    replacement = self.ids.get(value)
                elif field in (("report",), ("decisions",), ("tools",), ("report", "tools")):
                    visit(value, field)
                    continue
                else:
                    continue
                if replacement:
                    token = rb'("' + key.encode() + rb'": ?")' + re.escape(value.encode()) + b'"'
                    obj[key] = replacement
                    data = re.sub(token, lambda m: m[1] + replacement.encode() + b'"', data)
        expected = json.loads(data)
        visit(expected)
        require(json.loads(data) == expected, "identity outside reviewed fields")
        return data

    def snapshot(self):
        files = {}
        size = 0
        for area in ("published", "staged"):
            pointer = self.work / area / "current.json"
            if pointer.is_file():
                raw = pointer.read_bytes()
                doc = json.loads(raw)
                image = doc["image"]
                require(re.fullmatch(r"release-[0-9a-f]{32}" if self.plain else r"release-\d+-\d+", image) and (pointer.parent / image).is_dir(), image)
                if area == "published":
                    require(doc["review"] == json.loads((self.work / "approved.json").read_bytes())["review_id"], area)
                else:
                    require(doc["program"] == "reader" + self.compiler.suffix, area)
                    if area+"/"+image not in self.releases:
                        require(fingerprint(pointer.parent / image / doc["program"]) ==
                                fingerprint(self.work / "client/reader/build" / doc["program"]), "staged bytes")
                self.releases.setdefault(area+"/"+image, f"{area}/$image{len(self.releases)}")
        for p in sorted(self.work.rglob("*")):
            path = p.relative_to(self.work).as_posix()
            require(not p.is_symlink() and not p.name.startswith(".stage-"), path)
            parts = path.split("/")
            prefix = "/".join(parts[:2])
            key = self.releases.get(prefix, prefix) + path[len(prefix):]
            if p.is_dir():
                files[key + "/"] = ""
                continue
            size += p.stat().st_size
            if path in ("inspect.json", "approved.json", "decisions.json", "changed.json",
                        "canvas/inspect.json", "canvas/decisions.json"):
                data = p.read_bytes()
                if path.endswith("decisions.json") and (p.parent / "inspect.json").exists():
                    self.document("inspect.json", (p.parent / "inspect.json").read_bytes())
                files[key] = digest(self.document(path, data))
            elif path in ("published/current.json", "staged/current.json"):
                data = p.read_bytes()
                doc = json.loads(data)
                image = doc["image"]
                alias = self.releases[parts[0]+"/"+image].split("/")[1]
                require(data.count(image.encode()) == 1, path)
                files[key] = digest(self.rewrite(doc, data.replace(image.encode(), alias.encode())))
            elif path == "client/reader/build/reader" + self.compiler.suffix or re.fullmatch(
                    r"staged/release-(?:[0-9a-f]{32}|[0-9]+-[0-9]+)/reader" + re.escape(self.compiler.suffix), path):
                files[key] = digest(consumer_image(p.read_bytes()))
            else:
                files[key] = fingerprint(p)
        self.disk = max(self.disk, size)
        return files

    def execute(self, binary, env, cwd, *args, error=None, **extra):
        argv = [str(x) for x in args]
        settings = dict(env, MEO_BIND_REPORT="1", **extra)
        start = time.monotonic_ns()
        with tempfile.TemporaryFile() as stdout, tempfile.TemporaryFile() as stderr:
            with subprocess.Popen([binary, "--compiler", self.compiler, *argv], cwd=cwd,
                                  stdout=stdout, stderr=stderr, env=settings) as child:
                try:
                    child.wait(timeout=420)
                except subprocess.TimeoutExpired:
                    child.kill()
                    child.wait()
                    raise
                elapsed = (time.monotonic_ns()-start)/1e6
                peak = peak_bytes(child)
            stdout.seek(0)
            stderr.seek(0)
            out, err = stdout.read(), stderr.read()
        if self.plain:
            match = re.search(rb"peak (\d+) (final 0)\r?\nallocation attempts (\d+)\r?\n$", err)
            require(match, (argv, err[-500:]))
            ledger = match[2]
            err = err[:match.start()]
        else:
            ledger = err.splitlines()[-1] if err else b""
            require(ledger == LEDGER, (argv, err[-500:]))
            err = err[:err.rfind(LEDGER)]
        require(child.returncode == int(error is not None) and (not error or error.encode() in err),
                (argv, child.returncode, err[-500:]))
        self.rows.append(dict(args=argv, env=settings, cwd=str(cwd), exit=child.returncode, ledger=ledger,
                              stdout=out, stderr=err, tree=self.snapshot(), ms=elapsed, peak=peak))
        return out.decode().strip()

def project_run(*args, cwd, env):
    # Avoid background pipe-reader threads when measuring process handles.
    with tempfile.TemporaryFile() as stdout, tempfile.TemporaryFile() as stderr:
        result = subprocess.run(args, cwd=cwd, env=env, stdout=stdout, stderr=stderr, timeout=120)
        stderr.seek(0)
        require(result.returncode == 0, (args, stderr.read()[-1000:]))
        stdout.seek(0)
        return stdout.read().decode().strip()


def exercise(binary, compiler, root, inputs, env, support, plain=False):
    work = root.parent / "run"
    work.mkdir()
    try:
        trace = Trace(binary, compiler, work, plain)

        def invoke(*args, **kw):
            return trace.execute(binary, env, work, *args, **kw)

        for arg in ("--help", "-h"):
            invoke(arg)
        for cmd in COMMANDS:
            invoke(cmd, error="wrong argument count")
        for _ in range(3):
            invoke("generate-support", "probe.h", "--prefix", "Probe", "--slots", "2")
        require(fingerprint(work/"probe.h") == "f747adca3514ac9611d94f4eb8ced13b2bc14a510016e22b14d6d33482dde19b", "header")
        invoke("generate-support", "bad.txt", "--prefix", "Probe", "--slots", "2", error="support header")
        for bad, reason in [([], "expected an author command"), (["--unknown"], "missing argument"),
                            (["inspect", "a", "b", "--symbols", "--constants"], "missing argument"),
                            (["inspect", "a", "b", "--zz", "2", "--aa", "3"], "unexpected option --aa"),
                            (["generate-support", "x.h", "--slots", "2"], "missing field prefix"),
                            (["generate-support", "x.h", "--prefix", "P"], "missing field slots")]:
            invoke(*bad, error=reason)
        for slots, reason in [("-", "invalid integer"), ("", "missing number"),
                              ("+2", "invalid or oversized"), (" 2", "invalid or oversized"),
                              ("12676506002282294014967032053769", "registry slots"),
                              ("12676506002282294014967032053770", "invalid or oversized"),
                              ("18446744073709551615", "registry slots"),
                              ("-1", "registry slots"), ("0", "registry slots"), ("65537", "registry slots")]:
            invoke("generate-support", "x.h", "--prefix", "P", "--slots", slots, error=reason)
        for prefix in ("_P", "1a", "a.b", "non-ascii"):
            invoke("generate-support", "x.h", "--slots", "1", "--prefix", prefix, error="identifier")
        invoke("--root", ".", "generate-support", "edge.h", "--slots", "0", "--prefix", "P",
               "--prefix", "A_B3", "--slots", "00065536")
        if not support:
            control(compiler, binary, env, work, executor=trace.execute, project_run=project_run)
            invoke("verify-constants", "meter/meter.h", "inspect.json", "--finals", "finals.meo")
            invoke("sample", "canvas", inputs/SAMPLES["canvas"], "canvas")
            release = work / "release"
            release.mkdir()
            (release/"answer.meo").write_bytes((work/"answer.meo").read_bytes())
            target = json.loads((work/"inspect.json").read_bytes())["target"]
            platform = {"darwin": "macos", "win32": "windows", "linux": "linux"}[sys.platform]
            arch = target.split("-")[0].replace("aarch64", "arm64")
            receipt = release/"receipt.json"
            receipt.write_bytes(compact(dict(format="meo-native-release-1", target=target, empty=[],
                                configuration=dict(platform=platform+"-"+arch),
                                files={"answer.meo": fingerprint(release/"answer.meo")})))
            pin = fingerprint(receipt)
            invoke("verify-release", "release", "--digest", pin)
            receipt.write_bytes(receipt.read_bytes()+b" ")
            invoke("verify-release", "release", "--digest", pin, error="trusted SHA-256")
        return trace
    finally:
        work.rename(root / "output")


def check_handles(before, stage):
    # A signalled Windows child may still be completing handle teardown.
    # Allow a short settling period, never an extra retained handle.
    import gc
    gc.collect()
    samples = [handles()]
    for _ in range(10 if os.name == "nt" else 0):
        if samples[-1] == before:
            break
        time.sleep(0.05)
        samples.append(handles())
    require(samples[-1] == before, (stage + " handle imbalance", before, samples))


def summary(trace):
    support = [r["ms"] for r in trace.rows if r["args"][:1] == ["generate-support"] and not r["exit"]]
    return dict(binary_bytes=trace.binary.stat().st_size, sha256=trace.author,
                calls=len(trace.rows), support_median_ms=round(median(support), 3),
                retained_bytes=trace.disk, child_peak=max(r["peak"] for r in trace.rows))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("compiler", "reference", "candidate", "generated", "inputs", "report"):
        parser.add_argument("--"+name, required=True, type=Path)
    parser.add_argument("--support-only", action="store_true")
    parser.add_argument("--instrumented", action="store_true")
    parser.add_argument("--observe-warmup", action="store_true",
                        help="sample idle Windows parent handles for 90 seconds before the measured comparison")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    reference = args.reference.resolve(strict=True)
    candidate = args.candidate.resolve(strict=True)
    manifest = fingerprints(compiler, reference, args.generated, args.inputs)
    controls()
    with tempfile.TemporaryDirectory(prefix="phase21 ") as tmp:
        root = Path(tmp).resolve()
        clean = isolated(root)
        env = {k: v for k, v in clean.items() if k.upper() in {
            "SYSTEMROOT", "COMSPEC", "WINDIR", "PATH", "TMP", "TEMP", "TMPDIR", "HOME",
            "USERPROFILE", "LOCALAPPDATA", "APPDATA", "PATHEXT", "SYSTEMDRIVE"}}
        env.update(LC_ALL="C", SOURCE_DATE_EPOCH="1000000000")
        if sys.platform == "darwin" and args.instrumented:
            env["ASAN_OPTIONS"] = "external_symbolizer_path=/usr/bin/atos:detect_leaks=0"
        for folder in ("left", "right"):
            (root/folder).mkdir()
        import gc
        for binary in (reference, candidate):
            with subprocess.Popen([binary, "--help"], stdout=subprocess.DEVNULL,
                                  stderr=subprocess.DEVNULL) as warm:
                require(warm.wait(timeout=420) == 0, "warmup failed")
                peak_bytes(warm)
        del warm
        if os.name == "nt" and not args.support_only:
            # Exercise both code paths before taking the parent handle snapshot.
            for binary, instrumented in ((reference, False), (candidate, args.instrumented)):
                with tempfile.TemporaryDirectory(dir=root) as scratch:
                    exercise(binary, compiler, Path(scratch), args.inputs.resolve(), env, False, instrumented)
                gc.collect()
            if args.observe_warmup:
                # Observe the harness with no child running. Leave the exact
                # equality checks for both measured runs unchanged.
                for second in range(0, 91, 5):
                    if second:
                        time.sleep(5)
                    print("idle after warmup", second, handles(), flush=True)
        print("begin measured comparison", flush=True)
        gc.collect()
        before = handles()
        print("initial handles", before, flush=True)
        left = exercise(reference, compiler, root/"left", args.inputs.resolve(), env, args.support_only)
        check_handles(before, "reference")
        right = exercise(candidate, compiler, root/"right", args.inputs.resolve(), env, args.support_only, args.instrumented)
        check_handles(before, "candidate")
        require(len(left.rows) == len(right.rows), "call count")
        differences = []
        for a,b in zip(left.rows, right.rows):
            for row, trace in ((a,left), (b,right)):
                row["args"] = [str(Path(x).relative_to(trace.work)) if Path(x).is_absolute() and
                               trace.work in Path(x).parents else x for x in row["args"]]
                require(row["cwd"] == str(trace.work), row["cwd"])
                row["cwd"] = "."
            try:
                check_record(a,b)
            except ValueError as error:
                differences.append(str(error))
        require(not differences, differences[:6])
        print("PASS all command records match", flush=True)
        check_handles(before, "harness")
        results = dict(reference=summary(left), candidate=summary(right))
        # Keep environment values local. Persist only the names and a comparison fingerprint.
        records = [dict(args=row["args"], cwd=row["cwd"], exit=row["exit"],
                        stdout=row["stdout"].hex(), stderr=row["stderr"].hex(), tree=row["tree"],
                        env_keys=sorted(row["env"]), env_digest=digest(compact(row["env"])),
                        ms=round(row["ms"], 3)) for row in left.rows]
    require(not root.exists(), "temporary root retained")
    args.report.parent.mkdir(exist_ok=True, parents=True)
    args.report.write_text(json.dumps(dict(manifest=manifest, metrics=results, records=records),
                                      indent=2, sort_keys=True)+"\n", encoding="utf8")
    print("PASS differential comparison, five negative controls and cleanup", results)


if __name__ == "__main__":
    main()
