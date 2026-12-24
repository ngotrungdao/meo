# 11.5 — Source management

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

All six steps passed on Windows, Linux WSL and macOS. The [host record](phase-11-source.json)
pairs each candidate with its [11.4 installation](phase-11-context.json).
The public compiler ABI, revision 49 library, [V1 syntax](../../language/syntax.md) and
[ownership rules](../../language/ownership.md) are unchanged.

## Identity and lifetime

Each [registration](../../../compiler/src/source/source.c) creates an arena-owned
SourceFile. Its address identifies that input in the active CompilerContext.
The path is a display label. Two in-memory buffers with the same label can have
distinct identities. The existing module loader still deduplicates by package
and path. A SourceUnit retains its file across header discovery and parsing.
Standalone generated inputs register on first advance. Parser copies reuse
the same identity.

The caller keeps the NUL-terminated UTF-8 bytes and label immutable until
the build returns. The arena owns line offsets and comment records and releases
them with the graph on success or failure. Never publish an arena pointer
after return. In 11.6, copy any data needed by a longer-lived diagnostic
or arrange independent ownership before teardown.

## Position contract

- A SourceRange selects bytes from begin inclusive to end exclusive. A null file
  means no source origin. EOF has a file and an empty range at the input length.
  A leading UTF-8 BOM counts in raw offsets even when skipped by the parser.
- Lines and columns start at zero. LF starts a new line, including an empty
  trailing line. CRLF is one break. The offset before CR is the previous line
  end and the offset after LF is the next line start.
- Use source_position and source_offset for UTF-8 bytes, UTF-16 code units,
  UTF-32 scalars or display columns. Display uses four-column tab stops and
  one column per scalar, including combining marks. This convention does
  not measure glyphs or grapheme clusters. Both directions reject out-of-range
  positions, split scalars, half surrogate pairs and interiors of CRLF or tabs
  where the chosen encoding has no matching boundary.
- The [lexer](../../../compiler/src/frontend/lexer.c) keeps spelling independent of
  token meaning. Comment spans include delimiters and exclude line terminators
  on line comments. Lookahead and replay share ordered, deduplicated spans.
  Expressions and statements end at the last consumed token before trailing trivia.
  Declaration names retain their token ranges. This is a parsed syntax tree,
  not a complete lossless tree for incomplete files.

## Origin through lowering

[Template parsing](../../../compiler/src/frontend/parser_expressions.c) adds the
offset within the copied token to the original byte start. The copied cursor
remains available for emission. Existing V1 diagnostics retain their one-based
line behavior, including the template anchor. Editor positions use original
bytes even after intervening line breaks. Specializations retain a first use
and declaration spelling. Individual calls retain their own ranges. Interned
type names use the local spelling. Synthesized iteration nodes, constructors
and static getters inherit their source origins. String lowering copies the
receiver into the build arena before linking arguments.

The [probe](../../../tests/fixtures/source_ranges_probe.h) observes that copy at
the argument-lowering boundary in a test-only translation unit. It also checks
a specialized return, multiline interpolation, exact token and statement
slices, escaped spelling, replayed comments, equal labels, LF, CRLF, tabs,
combining and supplementary characters, EOF, malformed UTF-8 and an unfinished
comment. It checks both conversion directions at every byte in the mixed
Unicode sample and verifies cleanup before reuse.

## Measurements and rollback

| Host | Compiler bytes 11.4 → 11.5 | Rule cases | Additional memory checks |
| --- | ---: | ---: | --- |
| Windows | 1,267,200 → 1,283,072 | 88 passed | Allocation ledger |
| Linux WSL | 1,263,960 → 1,282,296 | 88 passed | ASan, UBSan and leak detection |
| macOS | 1,168,600 → 1,168,808 | 88 passed | leaks at exit reported zero leaked bytes |

All hosts passed four context probes and the architecture check with 245
inputs, 4,879 dependencies, 639 reviewed entries and nine negative controls.
The new context edge registers source files. The expanded context probe
peaked at 147,456 tracked bytes. The unchanged success/rejection/success
sequence grew from 20 to 22 allocation attempts and 320 to 352 KiB peak
with the added syntax metadata and indexes. Both probes ended at zero.
Basic and text runtime peaks stayed at 184 and 216 bytes with 9 and 10
attempts respectively and zero final bytes. Rejected builds preserved output.

Both sequence emissions matched the retained 11.1 C byte for byte with
identical input paths. In separate installation directories the basic and
text C files matched after replacing just octal-encoded directory names.
The shorter POSIX installation path saved 32 and 48 C bytes respectively.
Executable sizes matched. The record separates emission, native compile/link
and execution. Single samples do not establish a speed trend. Compiler
substage timings and a Windows system-wide leak scan were unavailable.
No live TCP, stress suites, fault sweeps or 10.10 rerun were performed.

Follow [the 11.4 commands](phase-11-context.md#reproduction-and-rollback)
with fresh output. Keep B at 11.1 for the rule matrix and same-path parity.
For phase11_baseline.py only, pass the 11.4 compiler as --reference.
The Windows pair lives under tiny/phase11/context1/windows and
tiny/phase11/context6/windows with probe1 and rules1 in context6.
The POSIX pairs use ~/vo4-baselines/11.4-context1/install and
~/vo4-baselines/11.5-source1/install. Run leak checks separately from timing.
For rollback verify the reference hashes and select the entire 11.4
installation with its sibling library. Preserve the failing input and logs.
