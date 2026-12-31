"""Build an installable VSIX for the minimal Meo VS Code extension."""

import argparse
import json
import hashlib
from pathlib import Path
import zipfile


ROOT = Path(__file__).resolve().parents[1]
EXTENSION = ROOT / "editors/vscode"


def read_package():
    return json.loads((EXTENSION / "package.json").read_text(encoding="utf-8"))


def manifest(package):
    engine = package.get("engines", {}).get("vscode", "*")
    return f"""<?xml version="1.0" encoding="utf-8"?>
<PackageManifest Version="2.0.0" xmlns="http://schemas.microsoft.com/developer/vsx-schema/2011">
  <Metadata>
    <Identity Language="en-US" Id="{package['name']}" Version="{package['version']}" Publisher="{package['publisher']}" />
    <DisplayName>{package.get('displayName', package['name'])}</DisplayName>
    <Description xml:space="preserve">{package.get('description', '')}</Description>
    <Tags>meo,language,debugger</Tags>
    <Categories>{', '.join(package.get('categories', []))}</Categories>
    <Properties>
      <Property Id="Microsoft.VisualStudio.Code.Engine" Value="{engine}" />
      <Property Id="Microsoft.VisualStudio.Code.ExecutesCode" Value="true" />
    </Properties>
  </Metadata>
  <Installation>
    <InstallationTarget Id="Microsoft.VisualStudio.Code" />
  </Installation>
  <Dependencies />
  <Assets>
    <Asset Type="Microsoft.VisualStudio.Code.Manifest" Path="extension/package.json" Addressable="true" />
    <Asset Type="Microsoft.VisualStudio.Services.Content.Details" Path="extension/README.md" Addressable="true" />
  </Assets>
</PackageManifest>
"""


CONTENT_TYPES = """<?xml version="1.0" encoding="utf-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension="json" ContentType="application/json" />
  <Default Extension="js" ContentType="application/javascript" />
  <Default Extension="md" ContentType="text/markdown" />
  <Default Extension="vsixmanifest" ContentType="text/xml" />
</Types>
"""


def extension_bytes(name):
    if name == "LICENSE.md":
        return (ROOT / "LICENSE").read_bytes()
    return (EXTENSION / name).read_bytes()


def extension_files():
    yield "LICENSE.md"
    yield "package.json"
    yield "README.md"
    yield "extension.js"
    yield "language-configuration.json"
    yield "syntaxes/meo.tmLanguage.json"
    for source in sorted((EXTENSION / "src").rglob("*.js")):
        yield source.relative_to(EXTENSION).as_posix()


def verify(output):
    # Validate copied bytes against this checkout, including every nested client.
    expected = {"extension/" + name: extension_bytes(name)
                for name in extension_files()}
    expected["extension.vsixmanifest"] = manifest(read_package()).encode()
    expected["[Content_Types].xml"] = CONTENT_TYPES.encode()
    with zipfile.ZipFile(output) as archive:
        if sorted(archive.namelist()) != sorted(expected):
            raise RuntimeError("missing, duplicate or unexpected VSIX files")
        for name, content in expected.items():
            if archive.read(name) != content:
                raise RuntimeError(f"stale VSIX entry: {name}")
    print(f"PASS VSIX {read_package()['version']} "
          f"sha256={hashlib.sha256(output.read_bytes()).hexdigest()}")


def build(output):
    package = read_package()
    output.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        entries = {"[Content_Types].xml": CONTENT_TYPES.encode("utf-8"),
                   "extension.vsixmanifest": manifest(package).encode("utf-8")}
        entries.update(("extension/" + relative, extension_bytes(relative))
                       for relative in extension_files())
        for name, content in sorted(entries.items()):
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            archive.writestr(info, content, compresslevel=9)
    verify(output)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--output", type=Path)
    action.add_argument("--verify", type=Path, help="reject an archive differing from this checkout")
    args = parser.parse_args()
    if args.verify:
        verify(args.verify)
        return 0
    package = read_package()
    output = args.output or ROOT / "dist" / (
        f"{package['name']}-{package['version']}.vsix")
    print(build(output.resolve()))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
