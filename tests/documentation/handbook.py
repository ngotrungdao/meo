"""Check documentation tooling against a small disposable handbook."""
from pathlib import Path
import sys

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
import tests

import tempfile
import unittest

from check_docs import check
from check_doc_examples import parse

META = "> **Status:** current · **Authority:** reference · **Owner:** docs"


class Handbook(unittest.TestCase):
    def test_lookup_tables(self):
        from check_docs import inventory_errors, ROOT

        def read(path):
            return (ROOT / path).read_text(encoding="utf8")

        vocab = read("compiler/src/frontend/lexer_vocabulary.h")
        table = read("compiler/src/sema/sema_expressions.c")
        symbols = read("docs/language/symbols.md")
        methods = read("docs/language/collections.md")

        def errors(words=symbols, rows=methods, header=vocab):
            return list(inventory_errors(header, words, table, rows))

        self.assertEqual(errors(), [])
        self.assertIn("switch arrow must link to control flow",
                      errors(symbols.replace("(control-flow.md)", "(closures.md)")))
        self.assertIn("unsupported do loop in symbol index",
                      errors(symbols + "\n- `do` [test](control-flow.md)"))
        self.assertIn("missing symbol added", errors(header=vocab + ' X("added")'))
        self.assertIn("missing symbol class", errors(symbols.replace("`class`", "")))
        self.assertIn("duplicate symbol class", errors(symbols + "\n- `class` [test](classes.md)"))
        renamed = errors(rows=methods.replace("`reserve(minCapacity)`", "`resize(n)`"))
        self.assertIn("missing method ('List', 'reserve', 'void')", renamed)
        self.assertIn("extra method ('List', 'resize', 'void')", renamed)

    def test_failures(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp).resolve()
            (root / "stdlib").mkdir()
            (root / "stdlib/providers.toml").write_text("stdlib_revision = 70")
            for file in ("README.md", "AGENTS.md"):
                (root / file).touch()
            docs = root / "docs"
            docs.mkdir()
            index = docs / "README.md"
            page = docs / "topic.md"
            index.write_text(f"# Index\n\n{META}\n\n[Topic](topic.md#usage)", encoding="utf8")
            text = f"# Topic\n\n{META}\n\n## Usage\n"
            page.write_text(text, encoding="utf8")
            self.assertEqual(check(root)[1], [])
            for change, reason in [
                (text + "[missing](no.md)", "missing target"),
                (text + "[bad slug](topic.md#us-age)", "missing anchor"),
                (text + "[fixture](../tests/absent.json)", "missing target"),
                (text + "[source](../compiler/missing.c)", "missing target"),
                (text + "[bad](topic.md#removed)", "missing anchor"),
                (text.replace("# Topic", "# Index"), "duplicate topic"),
                (text.replace(META, ""), "metadata"),
                (text + "Current stdlib revision 12", "revision is 70"),
                (text + "stdlib_revision = 32", "revision is 70"),
                (text + "[self](topic.md)", "needs an anchor"),
                (text + "[old](history/old.md)", "retired target"),
            ]:
                page.write_text(change, encoding="utf8")
                self.assertIn(reason, str(check(root)[1]))
            index.write_text(f"# Index\n\n{META}", encoding="utf8")
            self.assertIn("missing navigation", str(check(root)[1]))

    def test_markers(self):
        self.assertEqual(parse("// stdout: 1\\n2\nvoid main() {}")[2], "1\n2")
        self.assertEqual(parse("int64 xValue;")[0], "excerpt")
        for text in ("void main() {}", "// project: ../outside\n", "// error:", "// stdout typo"):
            with self.assertRaises(ValueError):
                parse(text)


if __name__ == "__main__":
    unittest.main()
