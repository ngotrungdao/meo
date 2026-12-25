"""Build an installable VSIX for the minimal Meo VS Code extension."""

import argparse
import json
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


def extension_files():
    yield "package.json"
    yield "README.md"
    yield "extension.js"
    yield "language-configuration.json"
    yield "syntaxes/meo.tmLanguage.json"
    yield from ("src/commands.js", "src/debug.js", "src/feedback.js",
                "src/lldb.js", "src/project.js")


def build(output):
    package = read_package()
    output.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("[Content_Types].xml", CONTENT_TYPES)
        archive.writestr("extension.vsixmanifest", manifest(package))
        for relative in extension_files():
            source = EXTENSION / relative
            if not source.is_file():
                raise FileNotFoundError(source)
            archive.write(source, "extension/" + relative)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    package = read_package()
    output = args.output or ROOT / "dist" / (
        f"{package['name']}-{package['version']}.vsix")
    print(build(output.resolve()))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
