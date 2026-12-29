"""Offline check of the Meo 0.1.0 toolchain source companion. Requires gpgv."""
import argparse
import csv
import hashlib
import json
import lzma
from pathlib import Path
import re
import subprocess
import tarfile
import zipfile


# Release review pins. A keyring supplied with the download is insufficient.
KEYS = {
    "ubuntu-archive-keyring.gpg": "80a36b0a6de2f69f49d2df75ef473ccde121e9e190b9ea01d20a4f63778d5c31",
    "msys2-keyring.gpg": "01d12d36bc5057a6e656376f49d137df41621b9f50b62c7f218527fd61468937",
    "msys2-revoked": "5764bf18cb8e03821466c5fc1a7a35ac42ee5fc094aab9b9b4f30defbe6f1e1a",
}
MSYS_SIGNER = "5F944B027F7FE2091985AA2EFA11531AA0AA7F57"
UBUNTU_SIGNER = "F6ECB3762474EDA9D21B7022871920D1991BC93C"


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def signed(keyring, signer, *files):
    result = subprocess.run(["gpgv", "--status-fd", "1", "--keyring", keyring, *files],
                            capture_output=True, text=True, timeout=120)
    status = result.stdout.splitlines()
    require(result.returncode == 0 and
            any(row.startswith("[GNUPG:] VALIDSIG " + signer + " ") for row in status) and
            not any(row.split(" ")[1] in ("EXPKEYSIG", "REVKEYSIG", "EXPSIG")
                    for row in status if row.startswith("[GNUPG:] ")),
            (files, result.stderr))


def verify_manifest(root):
    expected = set()
    for row in (root / "SHA256SUMS").read_text(encoding="utf8").splitlines():
        sha, name = row.split("  ", 1)
        item = root / name
        require(root in item.resolve().parents and not item.is_symlink() and
                item not in expected and digest(item) == sha, name)
        expected.add(item)
    require(expected == {p for p in root.rglob("*") if p.is_file() and p != root / "SHA256SUMS"},
            "unlisted or missing companion file")


def check_windows(root, records, notices):
    mapping = json.loads((root / "windows.json").read_bytes())
    revoked = (root / "keys/msys2-revoked").read_text().upper()
    require(MSYS_SIGNER not in revoked, "revoked source signer")
    covered = set()
    packages = {row["file"]: row for row in records}
    require(len(packages) == len(records) == 20, "Windows binary count")
    for name, binaries in mapping.items():
        require(Path(name).name == name and name.endswith(".src.tar.zst") and binaries, name)
        path = root / "windows" / name
        signed(root / "keys/msys2-keyring.gpg", MSYS_SIGNER, path.with_name(name + ".sig"), path)
        for binary in binaries:
            require(binary in packages and binary not in covered, binary)
            # Split packages such as clang and lld come from the llvm recipe.
            stem = binary.removeprefix("mingw-w64-x86_64-").removesuffix("-any.pkg.tar.zst")
            component, version, revision = stem.rsplit("-", 2)
            base = component
            if component in ("clang", "clang-libs", "compiler-rt", "lld", "llvm-libs", "llvm-tools"):
                base = "llvm"
            elif component in ("libstdc++", "libgcc"):
                base = "gcc"
            elif component == "libwinpthread":
                base = "winpthreads"
            require(name == f"mingw-w64-{base}-{version}-{revision}.src.tar.zst", binary)
            require(packages[binary]["license"] and
                    any(n.startswith("llvm/licenses/" + component + "/") for n in notices), binary)
            covered.add(binary)
    require(covered == set(packages) and len(mapping) == 12, "unmapped Windows binaries")
    print("PASS 20 Windows inputs, notices and 12 signed MSYS2 sources")


def check_linux(root, rows, notices):
    wanted = {(r["Source"], r["Source version"]) for r in rows}
    require(len(rows) == 24 and len(wanted) == 13 and all(r["Notice"] in notices for r in rows),
            "Linux inventory or notice mismatch")
    indices = root / "indices"
    matched, files = set(), {}
    for index in sorted(indices.glob("*_source_Sources.xz")):
        base, component = index.name.removesuffix("_source_Sources.xz").rsplit("_", 1)
        release = indices / (base + "_InRelease")
        signed(root / "keys/ubuntu-archive-keyring.gpg", UBUNTU_SIGNER, release)
        data = lzma.decompress(index.read_bytes())
        line = f"{hashlib.sha256(data).hexdigest()} {len(data)} {component}/source/Sources"
        require(any(" ".join(s.split()) == line for s in release.read_text().splitlines()), index)
        for entry in data.split(b"\n\n"):
            if not entry.startswith(b"Package: "):
                continue
            pkg = entry.split(b"\n", 1)[0][9:].decode("ascii")
            version = re.search(rb"^Version: (.+)$", entry, re.M)[1].decode("ascii")
            if (pkg, version) not in wanted:
                continue
            matched.add((pkg, version))
            block = re.search(rb"^Checksums-Sha256:\n((?: [^\n]+\n?)+)", entry, re.M)[1]
            names = set()
            for record in block.decode("ascii").splitlines():
                sha, size, filename = record.split()
                require(Path(filename).name == filename and len(sha) == 64, filename)
                require(files.setdefault(filename, (sha, int(size))) == (sha, int(size)), filename)
                names.add(filename)
            require(any(n.endswith(".dsc") for n in names) and any(".orig.tar." in n for n in names)
                    and any(".debian.tar." in n or ".diff." in n for n in names), pkg)
    require(wanted == matched, wanted - matched)
    for filename, (sha, size) in files.items():
        item = root / "linux" / filename
        require(item.stat().st_size == size and digest(item) == sha, filename)
    require(set(files) == {item.name for item in (root / "linux").iterdir()}, "Linux source set")
    print(f"PASS 24 Ubuntu inventory entries, 13 exact source versions, {len(files)} signed-index files")


def verify(root, assets):
    verify_manifest(root)
    for name, expected in KEYS.items():
        require(digest(root / "keys" / name) == expected, name)
    for name in ("artifacts.json", "windows-packages.json", "linux-packages.tsv"):
        require((root / name).read_bytes() == (assets / name).read_bytes(), name)
    release = json.loads((root / "artifacts.json").read_bytes())
    hosts = {"meo-0.1.0-" + suffix for suffix in
             ("windows-x64.zip", "linux-x64.tar.gz", "macos-arm64.tar.gz")}
    require(release["release"] == "0.1.0" and len(release["archives"]) == 3 and
            {row["file"] for row in release["archives"]} == hosts and
            all(row["revision"] == release["revision"] for row in release["archives"]),
            "wrong release version or mixed revisions")
    for record in release["archives"]:
        name = record["file"]
        require(Path(name).name == name and digest(assets / name) == record["sha256"], name)
    with zipfile.ZipFile(assets / "meo-0.1.0-windows-x64.zip") as z:
        check_windows(root, json.loads((root / "windows-packages.json").read_bytes()),
                      {item.filename for item in z.infolist() if item.file_size})
    with tarfile.open(assets / "meo-0.1.0-linux-x64.tar.gz", "r|gz") as t:
        notices = {item.name for item in t if item.isfile() and item.size}
    with (root / "linux-packages.tsv").open(encoding="utf8") as stream:
        check_linux(root, list(csv.DictReader(stream, delimiter="\t")), notices)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sources", type=Path)
    parser.add_argument("assets", type=Path)
    args = parser.parse_args()
    verify(args.sources.resolve(), args.assets.resolve())
