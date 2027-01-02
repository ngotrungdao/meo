"""Generate the Meo TextMate grammar from the lexer vocabulary header."""

import argparse
import json
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[1]
VOCABULARY = ROOT / "compiler/src/frontend/lexer_vocabulary.h"
GRAMMAR = ROOT / "editors/vscode/syntaxes/meo.tmLanguage.json"
CATEGORIES = ("CONTROL", "DECLARATION", "MODIFIER", "LITERALS",
              "OPERATOR_WORDS", "TYPES", "MASKS", "COMPARISONS", "SHIFTS", "OPERATORS", "PUNCTUATION")


def vocabulary():
    text = VOCABULARY.read_text(encoding="utf-8")
    result = {}
    for category in CATEGORIES:
        match = re.search(
            r"#define MEO_VOCABULARY_" + category + r"\(X\)((?:.|\n)*?)(?=\n\n)",
            text,
        )
        if not match:
            raise ValueError("missing vocabulary category " + category)
        words = re.findall(r'X\("([^"]+)"(?:, \w+)?\)', match.group(1).replace('""', ''))
        if not words:
            raise ValueError("empty vocabulary category " + category)
        result[category] = words
    for family in ("MASKS", "COMPARISONS", "SHIFTS"):
        result["OPERATORS"].extend(result.pop(family))
    return result


def radix_pattern():
    text = VOCABULARY.read_text(encoding="utf-8")
    return "|".join(
        f"0[{prefix}][{digits}](?:_?[{digits}])*"
        for prefix, digits in re.findall(r'X\("(\w+)", \d+, "([^"]+)"\)', text))


def word_pattern(words):
    alternatives = "|".join(re.escape(word) for word in
                            sorted(words, key=lambda item: (-len(item), item)))
    # Meo includes non-ASCII symbols, so regex word boundaries split legal names.
    part = r"(?:[a-zA-Z_0-9]|[^\x00-\x7f])"
    return r"(?<!" + part + ")(?:" + alternatives + ")(?!" + part + ")"


def token_pattern(tokens):
    return "(?:" + "|".join(re.escape(token) for token in
                           sorted(tokens, key=lambda item: (-len(item), item))) + ")"


def identifier_pattern():
    # Match the compiler's pinned Unicode version rather than the editor host's.
    digits = VOCABULARY.with_name("identifier_digits.h").read_text(encoding="utf-8")
    starts = [int(n, 16) for n in re.findall(r"0x[0-9a-fA-F]+", digits)]
    if not starts:
        raise ValueError("missing Unicode decimal blocks")
    excluded = "".join(chr(n) + "-" + chr(n + 9) for n in starts)
    return (r"(?:[a-zA-Z_]|[^\x00-\x7f" + excluded +
                  r"])(?:[a-zA-Z_0-9]|[^\x00-\x7f])*")


def word_selection():
    return {"pattern": identifier_pattern(), "flags": "u"}


def render():
    words = vocabulary()
    # Only header-backed C declarations retain the struct keyword.
    words["DECLARATION"].remove("struct")
    escape = {
        "name": "constant.character.escape.meo",
        "match": r"\\.",
    }
    embedded = {"include": "#embedded-expression"}
    identifier = identifier_pattern()
    grammar = {
        "name": "Meo",
        "scopeName": "source.meo",
        "fileTypes": ["meo"],
        "patterns": [
            {"include": "#comments"},
            {"include": "#strings"},
            {"include": "#numbers"},
            {"include": "#loop-labels"},
            {"include": "#native-replies"},
            {"include": "#keywords"},
            {"include": "#operators"},
            {"include": "#punctuation"},
            {"include": "#identifiers"},
        ],
        "repository": {
            "comments": {
                "patterns": [
                    {"name": "comment.line.triple-slash.meo",
                     "match": r"///.*$"},
                    {"name": "comment.line.double-slash.meo",
                     "match": r"//.*$"},
                    {"name": "comment.block.meo",
                     "begin": r"/\*", "end": r"\*/"},
                ]
            },
            "strings": {
                "patterns": [
                    {
                        "name": "string.quoted.template.meo",
                        "begin": "`",
                        "end": "`",
                        "patterns": [
                            escape,
                            {
                                "name": "meta.embedded.interpolation.meo",
                                "begin": r"\$\{",
                                "end": r"\}",
                                "patterns": [embedded],
                            },
                        ],
                    },
                    {"name": "string.quoted.double.meo",
                     "begin": '"', "end": '"',
                     "patterns": [escape]},
                    {"name": "constant.character.meo",
                     "begin": "'", "end": "'",
                     "patterns": [escape]},
                ]
            },
            "numbers": {
                "patterns": [
                    {"name": "constant.numeric.meo",
                     "match": r"\b(?:" + radix_pattern() + r"|[0-9](?:_?[0-9])*(?:\.[0-9](?:_?[0-9])*)?(?:[eE][+-]?[0-9](?:_?[0-9])*)?)\b"},
                ]
            },
            "loop-labels": {
                "patterns": [
                    {"name": "entity.name.label.meo",
                     "match": identifier + r"(?=\s*:\s*(?:while|for)\b)"},
                    {"match": r"\b(break|continue)\s+(" + identifier + r")(?=\s*;)",
                     "captures": {"1": {"name": "keyword.control.meo"},
                                  "2": {"name": "entity.name.label.meo"}}},
                ]
            },
            "native-replies": {
                "patterns": [
                    {"name": "support.type.builtin.meo",
                     "match": r"\bc_reply(?=\s*<)"},
                    {"match": r"(?<=>)\s*(limits)(?=\s*\(\s*[0-9])",
                     "captures": {"1": {"name": "storage.modifier.meo"}}},
                ]
            },
            "keywords": {
                "patterns": [
                    {"name": "keyword.control.meo",
                     "match": word_pattern(words["CONTROL"])},
                    {"match": r'\b(extern)\s+("C")\s+(struct)\b',
                     "captures": {"1": {"name": "keyword.declaration.meo"},
                                  "2": {"name": "string.quoted.double.meo"},
                                  "3": {"name": "keyword.declaration.meo"}}},
                    {"name": "keyword.declaration.meo",
                     "match": word_pattern(words["DECLARATION"])},
                    {"name": "storage.modifier.meo",
                     "match": word_pattern(words["MODIFIER"])},
                    {"name": "constant.language.meo",
                     "match": word_pattern(words["LITERALS"])},
                    {"name": "keyword.operator.word.meo",
                     "match": word_pattern(words["OPERATOR_WORDS"])},
                    {"name": "support.type.builtin.meo",
                     "match": word_pattern(words["TYPES"])},
                ]
            },
            "operators": {
                "patterns": [
                    {"name": "keyword.operator.meo",
                     "match": token_pattern(words["OPERATORS"])},
                ]
            },
            "punctuation": {
                "patterns": [
                    {"name": "punctuation.separator.meo",
                     "match": token_pattern(words["PUNCTUATION"])},
                ]
            },
            "identifiers": {
                "patterns": [
                    {"name": "variable.other.meo",
                     "match": identifier},
                ]
            },
            "embedded-expression": {
                "patterns": [
                    {"include": "#strings"},
                    {"include": "#loop-labels"},
                    {"include": "#keywords"},
                    {"include": "#numbers"},
                    {"include": "#operators"},
                    {"include": "#punctuation"},
                    {"include": "#identifiers"},
                ]
            },
        },
    }
    return json.dumps(grammar, ensure_ascii=False, indent=2) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true",
                        help="fail instead of writing when the grammar is stale")
    args = parser.parse_args()
    content = render().encode("utf-8")
    config_path = GRAMMAR.parent.parent / "language-configuration.json"
    config = json.loads(config_path.read_text(encoding="utf-8"))
    if args.check:
        if config.get("wordPattern") != word_selection():
            print("stale Meo word selection pattern", file=sys.stderr)
            return 1
        if not GRAMMAR.is_file() or GRAMMAR.read_bytes() != content:
            print("stale generated grammar: " + str(GRAMMAR.relative_to(ROOT)),
                  file=sys.stderr)
            return 1
        print("PASS Meo TextMate grammar is fresh")
        return 0
    GRAMMAR.parent.mkdir(parents=True, exist_ok=True)
    config["wordPattern"] = word_selection()
    config_path.write_bytes((json.dumps(config, ensure_ascii=False, indent=2) + "\n").encode("utf-8"))
    GRAMMAR.write_bytes(content)
    print("wrote " + str(GRAMMAR.relative_to(ROOT)))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
