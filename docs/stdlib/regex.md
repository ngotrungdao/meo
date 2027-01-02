# Regular expressions

> **Status:** current · **Authority:** package API · **Owner:** standard library

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Keep a missing group distinct from a successful empty match. The earlier examples below describe the Phase 47 baseline.

Use the current `std.regex` package and its [caller-owned results](../guides/migration.md). For a fixed
delimiter or exact text search, keep using `std.text` or the ordinary
[string operations](../language/strings.md#string-values). They avoid the
cost of compiling a pattern and allocating a matcher.

## Match and search

Run `meo create cli tags`. Replace `tags/src/tags/main.meo` with this code,
then run `meo run` in `tags`.

```meo
// project: tags
// stdout: true\n2\nCafé\n42/Café
module tags;
import std.regex;
import std.console { print };

void main() {
    own regex.Pattern id = new regex.Pattern("(?<name>\\p{L}+)-([0-9]+)");
    print(id.matches("Café-42"));
    weak regex.Pattern idView = &id;
    own regex.Results hits = new regex.Results(idView, "🙂 Café-42", 4);
    if (hits.count() > 0) {
        own regex.Span whole = new regex.Span();
        weak regex.Span wholeView = &whole;
        hits.at(0, wholeView);
        print(whole.startValue);
        print(hits.text(0, 1));
    }
    print(id.expandAll("Café-42", "$2/${name}", 80));
}
```

Expected lines are `true`, `2`, `Café` and `42/Café`. The emoji and the space
each count as one scalar. Use the [file search example](../../examples/regex_search/README.md)
to compare regex and literal searches, including the behavior on a bad pattern.
For a directory, `--suffix .txt` selects text files and `--json` groups
their scalar spans into one document. The search reuses a compiled pattern
and drops each file's results before opening the next file.

- `regex.matches(text, pattern)` compiles once per call. Reuse a local
  `regex.Pattern pOwner = new regex.Pattern(pattern);` for repeated work.
  Pass a weak view such as `regex.Pattern pView = pOwner;` to a constructor.
  Use weak views of caller-owned spans, statistics and lists for output parameters.
- `pOwner.matches(text)` requires the **whole** input. `pOwner.find(text, spanView)`
  fills a caller-owned `regex.Span` and returns true for a match.
  The fields `startValue` and `endValue` are
  zero-based `int64` scalar indices. The start is inclusive, the end exclusive.
  An empty span is a successful match.
- Search prefers the earliest start and then the first successful alternative.
  For input `aa`, searching `a|aa` finds `[0, 1)` while a whole-input match
  succeeds through the second branch.
- Matches do not overlap. After an empty match the next search begins one
  scalar later. Unmatched text is preserved. The final boundary is visited
  at most once. A pattern that matches the empty string can match an empty file.

## Pattern syntax

The table shows pattern text. Double backslashes inside a Meo string literal.
For example, write `"\\d+"` in source for the pattern `\d+`. Text read from a
file or command argument is already pattern text.

| Pattern | Meaning |
| --- | --- |
| `abc`, `.` | Exact scalars, or one scalar except LF |
| `^`, `$` | Absolute start and end, including after any final newline |
| `[a-z0-9]`, `[^x]` | Inclusive ranges, union, negation. Escape literal brackets and hyphens. |
| `\d`, `\w`, `\s` | ASCII digits, ASCII letters/digits/underscore, or space and codes 9–13 |
| `\D`, `\W`, `\S` | Complements of the ASCII sets |
| `\p{L}`, `\p{Nd}` | Unicode 17.0 letters or decimal digits. Uppercase `\P` complements them. |
| `\n`, `\r`, `\t`, `\f`, `\v`, `\a` | LF, CR, tab, form feed, vertical tab, bell |
| `\xHH`, `\uHHHH`, `\u{H}` | Hex scalar, with one to six digits in braces. Surrogates and values above U+10FFFF fail. |
| `(x)`, `(?<id>x)`, `(?P<id>x)`, `(?:x)` | Numbered, named and noncapturing groups |
| `x\|y` | Ordered alternatives. Empty alternatives are allowed. |
| `*`, `+`, `?`, `{m}`, `{m,}`, `{m,n}` | Greedy repetition. Append `?` for a lazy choice. |

Escape metacharacters with a backslash to match them literally. Repetition
binds more tightly than concatenation, which binds more tightly than choice.
Matching is case-sensitive and does not normalize text. Combining marks count
separately. There is no grapheme matching, flag syntax, word boundary
assertion, lookaround, recursion, backreference or embedded code.

## Captures and output

Create `new regex.Results(pView, text, maxMatches)` in a strong local or
embedded field. It owns the input value, names and spans independently of the
compiled pattern. `count()` returns the match count. `at(i, spanView)` writes
group zero into a caller-owned `regex.Span`. `group(i, g, spanView)` and
`named(i, name, spanView)` return true for participating captures.
`text(i, g)` explicitly
copies the substring, so request it only for groups you need. Group zero is
the entire match. Groups are numbered from one in opening order. Names are
unique ASCII identifiers, starting with a letter or underscore.

An unmatched group yields false and `text(i, g)` throws `PatternError`. A participating empty group yields a span
of length zero and text `""`. Repetition records the last successful capture
along the winning path. A zero-width loop stops when it would revisit the
same instruction at the same input position. `pOwner.groupCount()` includes
group zero. `pOwner.groupName(g)` returns an empty string for unnamed groups.

| Operation | Behavior |
| --- | --- |
| `pOwner.replaceFirst(text, literal, maxBytes)` | Replace just the first match |
| `pOwner.replaceAll(text, literal, maxBytes)` | Replace every match with literal text, including literal dollar signs |
| `pOwner.expandAll(text, template, maxBytes)` | Expand `$0`, numbered groups, `${name}` and `$$`. Validate references even on a miss. Unmatched captures contribute empty text. |
| `new regex.Parts(pView, text, maxItems)` | Owned split with `count()` and `at(i)`. Keep leading, trailing and adjacent empty fields. Omit separators and their captures. |

For an existing list, `pOwner.appendSpans(text, spansView, maxMatches)` appends
`List<embed regex.Span>` entries in group order for each hit.
Check `matched` for each entry before reading its bounds. The stride is
`groupCount()`. `pOwner.appendParts(text, stringsView, maxItems)` appends to a
`List<string>`. The caller owns the lists. An error rolls back appended items.
A list can retain increased capacity. Do not append during iteration.

## Bounds and errors

The first three operations in the table above return a new string on success.
The output limit covers the complete result, including unchanged input.
Choose the smallest practical limit. Split and match limits reject excess
items without truncation. Splitting always produces at least the tail field.

| Resource | Ceiling per operation or compiled pattern |
| --- | ---: |
| Pattern or replacement text | 16,384 UTF-8 bytes each |
| Group nesting / captures excluding group zero / name length | 64 / 32 / 64 ASCII characters |
| Counted repetition / program including accept | 1,000 / 4,096 instructions |
| Class intervals before merging | 8,192 |
| Input / output | 1,048,576 UTF-8 bytes each |
| Hits or split fields / capture spans including group zero | 65,536 / 262,144 |
| Matcher work including repeat searches | 64,000,000 units |

`regex.PatternError` covers invalid syntax, invalid references, expired arguments
and bad indices. `regex.LimitError` reports a resource bound. Both have
`reasonValue` and `offsetValue`. An offset identifies a scalar in the relevant pattern,
template or input, with `-1` for errors without a position. Whole-pattern size
rejection is reported at zero. Catch each with a typed Meo catch. Ordinary
misses do not throw. Allocation failure follows [Meo's cleanup rules](../memory/ownership.md).

## Costs and maintenance

The [compiler](../../stdlib/regex/src/regex/compiler.meo) emits value
instructions linked by indices. The [matcher](../../stdlib/regex/src/regex/matcher.meo)
keeps two ordered state lists, a visited table and a stack of branches and
capture undo records. No recursive backtracking or retained matcher cache is
needed. For span and capture searches, scalar and optional byte-offset tables
reserve up to one `int64` per input byte each, plus the end offset. With
`P` instructions and `G` groups including group zero, the two seed arrays
contain `2 × P × (1 + 2 × G)` integers. First-span searches use `G = 1`.
Replacement reserves the requested output capacity before copying.

Full matches read scalars sequentially from a UTF-8 snapshot and use one
temporary list of `4 × P` integers for visited states, two queues and delayed
branches. They still charge the two-slot work budget. Unescaped literals
without metacharacters up to eight bytes use exact equality or scalar-index
search after input validation. Splitting on a single literal ASCII character
scans the snapshot directly. Item errors still report scalar offsets.
`measure` always runs the general search for comparable work counters.

For a fixed pattern, a single search or full match takes linear work in the
input length. Each instruction is visited at most once per position. Class
membership uses binary search. Capture copying adds work proportional to the
group count. Repeated searches may rescan a suffix after a higher-priority
branch fails. The operation shares a finite work budget. `pOwner.measure(text, statsView)`
runs a first search and fills a caller-owned `regex.Stats` with instruction visits
(`visits`), interval probes (`classes`) and metered work (`workValue`,
including state-slot copies). These are counters, not elapsed times.

All regex code ships as Meo. The [Unicode table](../../stdlib/regex/src/regex/unicode.meo)
retains the Unicode License v3. Maintainers can verify it with
`python scripts/generate_regex_unicode.py --check` using a Python build
with Unicode 17.0.0. Consumers do not run the generator. The
[project tests](../../tests/stdlib/regex/regex_tests.py) use Python's regex
module as an independent reference only on the shared subset. The
[memory checks](../../tests/stdlib/regex/regex_memory.py) use the runtime
allocation ledger and small deterministic failure sweeps.

---

[Standard library](README.md) · [Documentation index](../README.md)
