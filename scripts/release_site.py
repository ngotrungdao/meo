"""Build a local versioned handbook. Build dependency: Markdown 3.9."""
import argparse
from html import escape, unescape
import os
from pathlib import Path
import re
import tempfile
from urllib.parse import unquote

from markdown import markdown
from check_docs import normalize_anchor
from package_vscode_extension import read_package

ROOT = Path(__file__).resolve().parents[1]
STYLE = """
body{font:17px/1.55 system-ui,sans-serif;background:#fbfcfa;color:#1b2d36;margin:0}
header{background:#133441;color:white;padding:18px 5%;position:sticky;top:0}
header a{color:white;margin-right:20px;font-size:15px}h1,h2,h3{line-height:1.25;scroll-margin-top:90px}
a{color:#006765;text-underline-offset:3px}main{max-width:940px;margin:42px auto;padding:0 5%;overflow-wrap:anywhere}
h2{margin-top:1.8em;border-top:1px solid #d3dedd;padding-top:1em}
pre{overflow:auto;padding:16px;background:#122e38;color:#f5f9f6;border-radius:6px}
code{font-size:.91em}table{border-collapse:collapse;display:block;overflow:auto}
td,th{padding:.55em;border:1px solid #c8d7d3;text-align:left}th{background:#e4f1ee}
blockquote{color:#47616b;margin-left:0}li{margin:.3em 0}"""


def build(root):
    version = read_package()["version"]
    pages = {p.resolve() for folder in ("docs", "examples")
             for p in (ROOT / folder).rglob("*.md") if "vendor" not in p.parts}
    providers = (ROOT / "stdlib/providers.toml").read_text(encoding="utf8")
    revision = re.search(r"(?m)^stdlib_revision\s*=\s*(\d+)", providers)[1]
    rendered = {}
    anchors = {}
    for path in sorted(pages):
        body = markdown(path.read_text(encoding="utf8"), extensions=["tables", "fenced_code", "toc", "sane_lists"],
                        extension_configs={"toc": {"slugify": lambda text, _: normalize_anchor(text)}})
        rendered[path] = body
        anchors[path] = set(re.findall(r'\bid="([^"]+)"', body))

    def emit(path, title, body):
        target = root / path
        target.parent.mkdir(parents=True, exist_ok=True)
        base = os.path.relpath(root, target.parent).replace("\\", "/")
        links = [("index.html", "Meo " + version), ("docs/getting-started/installation.html", "Install"),
                 ("docs/getting-started/first-program.html", "Tutorial"), ("api.html", "API"),
                 ("docs/getting-started/examples.html", "Examples")]
        nav = "".join(f'<a href="{base}/{url}">{label}</a>' for url, label in links)
        target.write_text('<!doctype html><html lang="en"><meta charset="utf-8">'
                          '<meta name="viewport" content="width=device-width, initial-scale=1">'
                          f'<title>{escape(title)} · Meo {version}</title><style>{STYLE}</style>'
                          f'<body><header>{nav}</header><main>{body}</main></body></html>', encoding="utf8")

    listing = []
    for path, body in rendered.items():
        out = path.relative_to(ROOT).with_suffix(".html")
        def link(m):
            href = unescape(m[1])
            if href.startswith(("https://", "http://", "mailto:")):
                return m[0]
            raw, _, anchor = unquote(href).partition("#")
            dest = (path.parent / raw).resolve() if raw else path
            if dest not in rendered:
                # Never publish arbitrary checkout files via a source link.
                return 'title="Source checkout · ' + escape(href) + '"'
            url = os.path.relpath(dest.with_suffix(".html"), path.parent).replace("\\", "/")
            anchor = anchor if anchor in anchors[dest] else normalize_anchor(anchor)
            if anchor and anchor in anchors[dest]:
                url += "#" + anchor
            return 'href="' + escape(url) + '"'
        title = next((s[2:] for s in path.read_text(encoding="utf8").splitlines() if s.startswith("# ")), path.stem)
        emit(out, title, re.sub(r'href="([^"]*)"', link, body))
        listing.append(f'<li><a href="{escape(out.as_posix())}">{escape(title)}</a></li>')

    api = ["<h1>Standard package index</h1><p>Public declarations by module. See the language and package guides below for methods, limits and examples.</p>"]
    for pkg in sorted((ROOT / "stdlib").glob("*/meo.toml")):
        source = pkg.parent / "src"
        names = []
        for f in sorted(source.rglob("*.meo")):
            names.extend(re.findall(r"^public\s+([^\n{]+)", f.read_text(encoding="utf8"), re.M))
        api.append(f"<h2>std.{escape(pkg.parent.name)}</h2><pre>" + escape("\n".join(names)) + "</pre>")
    emit("api.html", "API", "".join(api) + "<h2>Guides and examples</h2><ul>" + "".join(listing) + "</ul>")
    emit("index.html", "Release", f'<h1>Meo {version}</h1><p>Local candidate · Standard library revision {revision}</p>'
         '<h2>Start here</h2><p><a href="docs/README.html">Documentation and support</a></p>'
         '<p><a href="docs/language/principles.html">Language specification</a> · '
         '<a href="docs/guides/redistribution.html">Redistribution</a></p><h2>Handbook</h2><ul>' + "".join(listing) + "</ul>")
    for page in root.rglob("*.html"):
        for ref in re.findall(r'href="([^"]+)"', page.read_text(encoding="utf8")):
            if ref.startswith(("http:", "https:", "mailto:")):
                continue
            dest = (page.parent / unescape(ref).split("#")[0]).resolve()
            if root not in dest.parents or not dest.is_file():
                raise RuntimeError((page, ref))
    print("PASS", len(rendered) + 2, "handbook pages and local link targets")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("destination", type=Path)
    dest = p.parse_args().destination.resolve() / read_package()["version"]
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.exists():
        raise FileExistsError(dest)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        staged = Path(tmp) / "site"
        build(staged)
        staged.rename(dest)
