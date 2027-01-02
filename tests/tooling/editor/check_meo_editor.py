"""Validate the minimal Meo VS Code editor assets and generated grammar."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import re
import subprocess
import sys
import tempfile
import zipfile


ROOT = TESTS.parent
EXTENSION = ROOT / "editors/vscode"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    package = json.loads((EXTENSION / "package.json").read_text(encoding="utf-8"))
    contributes = package.get("contributes", {})
    languages = contributes.get("languages", [])
    if len(languages) != 1:
        raise RuntimeError("extension must contribute exactly one language")
    language = languages[0]
    if language.get("id") != "meo" or ".meo" not in language.get("extensions", []):
        raise RuntimeError("extension language contribution is not Meo/.meo")
    configuration = EXTENSION / language.get("configuration", "")
    grammar = contributes.get("grammars", [])
    if len(grammar) != 1 or grammar[0].get("language") != "meo" or \
            grammar[0].get("scopeName") != "source.meo":
        raise RuntimeError("extension grammar contribution is incomplete")
    grammar_path = EXTENSION / grammar[0].get("path", "")
    if not (EXTENSION / "extension.js").is_file():
        raise RuntimeError("extension main file is missing")
    for name in ("commands.js", "debug.js", "feedback.js", "lldb.js", "project.js",
                 "lsp/rpc.js", "lsp/client.js", "lsp/providers.js"):
        if not (EXTENSION / "src" / name).is_file():
            raise RuntimeError("extension source file is missing: " + name)
    if "onLanguage:meo" not in package.get("activationEvents", []):
        raise RuntimeError("extension is not activated when a Meo file opens")
    command_ids = {item.get("command") for item in contributes.get("commands", [])}
    required_commands = {"meo.createProject", "meo.build", "meo.run", "meo.debug",
                         "meo.check", "meo.test", "meo.showLspLog", "meo.restartLsp"}
    if not required_commands <= command_ids:
        raise RuntimeError("extension commands are incomplete: " +
                           repr(sorted(required_commands - command_ids)))
    if not any(item.get("command") == "meo.createProject"
               for item in contributes.get("commands", [])):
        raise RuntimeError("create command contribution is missing")
    settings = contributes.get("configuration", {}).get("properties", {})
    if settings.get("meo.compilerPath", {}).get("type") != "string":
        raise RuntimeError("meo.compilerPath setting is missing")
    debuggers = contributes.get("debuggers", [])
    if len(debuggers) != 1 or debuggers[0].get("type") != "meo":
        raise RuntimeError("Meo debugger contribution is missing")
    launch = debuggers[0].get("configurationAttributes", {}).get("launch", {})
    if "program" not in launch.get("properties", {}) or \
            "cwd" not in launch.get("properties", {}):
        raise RuntimeError("Meo debugger launch attributes are incomplete")
    if not debuggers[0].get("initialConfigurations"):
        raise RuntimeError("Meo debugger initial configuration is missing")
    if not configuration.is_file() or not grammar_path.is_file():
        raise RuntimeError("extension configuration or grammar file is missing")

    config = json.loads(configuration.read_text(encoding="utf-8"))
    comments = config.get("comments", {})
    if comments.get("lineComment") != "//" or \
            comments.get("blockComment") != ["/*", "*/"]:
        raise RuntimeError("language configuration comments do not match Meo")
    brackets = {tuple(pair) for pair in config.get("brackets", [])}
    if brackets != {("{", "}"), ("[", "]"), ("(", ")")}:
        raise RuntimeError("language configuration brackets do not match Meo")

    import generate_meo_textmate as generator
    expected = generator.render().encode("utf-8")
    if grammar_path.read_bytes() != expected:
        raise RuntimeError("stale generated grammar: run python scripts/generate_meo_textmate.py")
    stripped = expected.decode("utf-8")
    for category, words in generator.vocabulary().items():
        if category in ("OPERATORS", "PUNCTUATION"):
            continue
        for word in words:
            if json.dumps(word, ensure_ascii=False)[1:-1] not in stripped:
                raise RuntimeError("grammar is missing " + category + " token " + word)
    syntax = json.loads(stripped)
    keywords = syntax["repository"]["keywords"]["patterns"]
    assert any((match := re.match(rule["match"], 'extern "C" struct Point')) and
               match.group(0).endswith("struct") for rule in keywords)
    assert any(rule.get("name") == "keyword.declaration.meo" and
               re.fullmatch(rule["match"], "record") for rule in keywords)
    assert not any((match := re.match(rule["match"], 'export "C" struct Point')) and
                   match.group(0).endswith("struct") for rule in keywords)
    assert not any(re.match(rule["match"], "struct Point") for rule in keywords)
    for word in ("final", "own", "embed", "weak", "alias", "try", "copy"):
        assert any(re.fullmatch(rule["match"], word) for rule in keywords), word
        assert not any(re.search(rule["match"], "★" + word) for rule in keywords), word
    for word in ("value", "object", "do"):
        assert not any(re.fullmatch(rule["match"], word) for rule in keywords), word
    assert config["wordPattern"] == generator.word_selection()
    identifier = re.compile(syntax["repository"]["identifiers"]["patterns"][0]["match"])
    for word in ("đôi_mắt", "★count", "́mark", "x٣", "𐐀"):
        assert identifier.fullmatch(word), word
    for word in ("٣x", "０x", "𝟡test", "1abc"):
        assert not identifier.fullmatch(word), word
    number = re.compile(syntax["repository"]["numbers"]["patterns"][0]["match"])
    for literal in ("0o7_55", "0O0", "0xFe_ED", "0B1_0", "0_001", "1_2.0_5e-0_2"):
        if not number.fullmatch(literal):
            raise RuntimeError("missing numeric token " + literal)
    for bad in ("0o", "0o8", "0O_7", "0x", "0b2", "1__0", "1_.0", "0x_1", "1e_2"):
        if number.fullmatch(bad):
            raise RuntimeError("malformed numeric token " + bad)
    operators = syntax["repository"]["operators"]["patterns"]
    for shift in ("<<", ">>"):
        assert any(re.fullmatch(rule["match"], shift) for rule in operators)
    for name in ("comments", "strings", "numbers", "keywords", "operators",
                 "punctuation", "embedded-expression"):
        if name not in syntax.get("repository", {}):
            raise RuntimeError("grammar repository is missing " + name)

    reply, limits = syntax["repository"]["native-replies"]["patterns"]
    sample = "c_reply<(copy List<uint8>), bool> limits(2048, 1025) cb"
    assert re.match(reply["match"], sample)
    assert re.search(limits["match"], sample).group(1) == "limits"
    assert not re.search(limits["match"], "return limits(1, 2);")
    assert not re.search(reply["match"], "int64 c_reply = 1;")
    declaration, jump = syntax["repository"]["loop-labels"]["patterns"]
    assert declaration["name"] == jump["captures"]["2"]["name"] == "entity.name.label.meo"
    assert jump["captures"]["1"]["name"] == "keyword.control.meo"
    for text in ("outer: while (true)", "vòng : for (int64 xValue in listOwner)"):
        assert re.match(declaration["match"], text)
    for text in ("case 1:", "xValue: int64", "default:", "continue;"):
        assert not re.match(declaration["match"], text)
    for keyword in ("break", "continue"):
        assert re.match(jump["match"], keyword + " vòng;").groups() == (keyword, "vòng")
        assert not re.match(jump["match"], keyword + ";")

    with tempfile.TemporaryDirectory(prefix="meo-editor-project-") as directory:
        result = subprocess.run([str(compiler), "create", "cli", "editor_probe"],
                                cwd=directory, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if result.returncode:
            raise RuntimeError("editor project create failed: " +
                               result.stderr.decode("utf-8", "replace"))
        created = Path(directory) / "editor_probe" / "src" / "editor_probe" / "main.meo"
        subprocess.run([str(compiler), "build"], cwd=Path(directory) / "editor_probe",
                       check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        executed = subprocess.run([str(compiler), "run"], cwd=Path(directory) / "editor_probe",
                                  check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if executed.stdout.replace(b"\r\n", b"\n") != b"Hello, world!\n":
            raise RuntimeError("packaging regression project did not run correctly")
        if not created.is_file() or ".meo" not in language["extensions"]:
            raise RuntimeError("created project source is not covered by the Meo language")
        source = created.read_text(encoding="utf-8")
        if "module" not in source or "void main()" not in source:
            raise RuntimeError("created project source no longer exercises Meo syntax")
        vsix = Path(directory) / "meo.vsix"
        packaged = subprocess.run(
            [sys.executable, str(ROOT / "scripts/package_vscode_extension.py"),
             "--output", str(vsix)], cwd=ROOT,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if packaged.returncode or not vsix.is_file():
            raise RuntimeError("VSIX packaging failed: " +
                               packaged.stderr.decode("utf-8", "replace"))
        repeated = Path(directory) / "repeated.vsix"
        subprocess.run([sys.executable, str(ROOT / "scripts/package_vscode_extension.py"),
                        "--output", str(repeated)], cwd=ROOT, check=True,
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if repeated.read_bytes() != vsix.read_bytes():
            raise RuntimeError("VSIX packaging is not deterministic")
        with zipfile.ZipFile(repeated) as deterministic:
            if deterministic.namelist() != sorted(deterministic.namelist()):
                raise RuntimeError("VSIX entries are not sorted")
            for entry in deterministic.infolist():
                if entry.date_time != (1980, 1, 1, 0, 0, 0) or entry.create_system != 3 \
                        or entry.external_attr != 0o100644 << 16:
                    raise RuntimeError("VSIX metadata depends on the host or build time")
        with zipfile.ZipFile(vsix) as archive:
            names = set(archive.namelist())
            for required in ("[Content_Types].xml", "extension.vsixmanifest",
                             "extension/package.json", "extension/extension.js", "extension/LICENSE.md",
                             "extension/src/tests.js"):
                if required not in names:
                    raise RuntimeError("VSIX is missing " + required)
            manifest = archive.read("extension.vsixmanifest").decode("utf-8")
            if f'Id="{package["name"]}"' not in manifest or \
                    f'Publisher="{package["publisher"]}"' not in manifest:
                raise RuntimeError("VSIX identity does not match package.json")
            if archive.read("extension/package.json") != \
                    (EXTENSION / "package.json").read_bytes():
                raise RuntimeError("VSIX package.json differs from source")
            for source in (EXTENSION / "src").rglob("*.js"):
                required = "extension/" + source.relative_to(EXTENSION).as_posix()
                if required not in names:
                    raise RuntimeError("VSIX is missing extension source " + required)

            for omit in (True, False):
                stale = Path(directory) / "stale.vsix"
                with zipfile.ZipFile(stale, "w") as broken:
                    for name in archive.namelist():
                        if omit and name.startswith("extension/src/lsp/"):
                            continue
                        broken.writestr(name, b"stale" if name == "extension/src/lsp/client.js"
                                        else archive.read(name))
                check = subprocess.run([sys.executable, ROOT / "scripts/package_vscode_extension.py",
                                        "--verify", stale], capture_output=True)
                if not check.returncode or b"VSIX" not in check.stderr:
                    raise RuntimeError("VSIX verification missed a stale language client")
    print("PASS Meo VS Code editor assets")


if __name__ == "__main__":
    main()
