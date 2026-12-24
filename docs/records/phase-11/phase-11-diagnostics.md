# 11.6 — Structured compiler diagnostics

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

All seven steps passed the focused checks on Windows, Linux WSL and macOS.
See the [measurements and installation hashes](phase-11-diagnostics.json),
[range contract](phase-11-source.md) and [V1 rules](../../language/specification.md).

## Collection and lifetime

The internal [compiler_check_sources entry](../../../compiler/src/core/compiler.c)
takes borrowed in-memory sources and a caller-owned [DiagnosticReport](../../../compiler/src/core/context/compiler_context.h).
It resets that report for each invocation and runs the existing front end
through specialization sealing. It has no output destination and never
enters emit_program. Success covers only the checks reached by this entry.
Package resolver integration and errors still detected in C generation
remain downstream work in 11.9 and 11.16. Use the ordinary build for final
acceptance. The public embedding ABI and language rules are unchanged.

Each record stores a 32-bit FNV-1a identifier over the untranslated format
template, severity, primary span, optional declaration and origin spans,
legacy line and formatted message. Arguments do not affect the identifier.
Editing a template may change its ID and hashes can collide. Treat these IDs
as internal until an external diagnostic catalog is defined.

Spans copy a registration ordinal, half-open byte offsets and a path.
Ordinals start at one within a build. Zero marks an unavailable source,
including failures before source registration. Resolve offsets against the
same input version. Duplicate functions identify the earlier declaration.
While a generic specialization is active, its declaration and first use
supply context for the error inside its body. The legacy line remains
independent of editor offsets, including in templates.

The report retains no arena or input pointers. The caller can read it
after either outcome until it is overwritten. Storage is bounded at
16 records, each with 512 bytes for the message and 256 per path including
terminators. A truncation flag covers any clipped field. Treat clipped
bytes as incomplete, especially at multibyte boundaries. The limit flag
means collection stopped at capacity. Default V1 rendering prints only
the first error, using the full path and original arguments if necessary.
It does not allocate an editor report.

## Recovery boundaries

Only missing required tokens and expected identifiers in an active
[statement checkpoint](../../../compiler/src/frontend/parser_statements.c)
can recover in detailed mode. The parser restores the statement start and
replays lexer tokens through a semicolon outside nested braces or the end
of a nested braced construct. Every iteration consumes a token or stops.
A closing brace belonging to the caller, EOF or the record limit stops
recovery. A malformed statement can absorb following text up to the next
boundary. Diagnostics after the first are best effort within that block.

A damaged block aborts before returning a partial tree. Other failures
go directly to invocation cleanup. Allocation failures and invalid internal
states use explicit fatal exits, even inside recovery. Normal CLI builds
never open a statement checkpoint. No failed tree can reach emission via
the recovery path. Follow [compiler lifetime rules](phase-11-context.md)
for arena, nested invocation and stream cleanup.

## Three-host verification

| Host | Compiler bytes 11.5 → 11.6 | V1 cases | Paired CLI rejections | Memory evidence |
| --- | ---: | ---: | ---: | --- |
| Windows | 1,283,072 → 1,292,288 | 88 | 9 | Tracked allocations |
| Linux WSL | 1,282,296 → 1,291,504 | 88 | 9 | ASan, UBSan and leak detection |
| macOS | 1,168,808 → 1,169,160 | 88 | 9 | leaks at exit reported zero leaked bytes |

The [in-process probe](../../../tests/fixtures/diagnostic_probe.h) checks
ordered independent errors, repeatability, copied data, nested blocks,
EOF, unterminated comments, declaration and specialization origins, capacity,
truncation, fatal exits and successful reuse. All four context probes passed.
The [paired CLI checks](../../../tests/harness/phase11_diagnostics.py) compared
exit status, stdout and stderr byte for byte, including an 800-byte token
and multiline interpolation. Every rejection preserved the existing C file.
Architecture checks passed with 245 inputs, 4,892 dependencies, 660 policy
entries and nine negative controls.

The context probe peaked at 144 KiB. The repeated-build arena remained at
352 KiB with 22 allocation attempts. Both returned to zero tracked bytes.
The caller-owned fixed report is outside the arena. Basic and text runtime
peaks remained 184 and 216 bytes with 9 and 10 attempts and zero final bytes.
Same-path sequence emissions matched the retained 11.1 files exactly.
Basic and text programs matched after normalizing encoded installation and
fixture paths. C and executable sizes were unchanged. Timings are individual
observations, with no separate compiler substage instrumentation. Windows
had no independent system leak scan. Stress suites, live TCP, full fault
sweeps and 10.10 were excluded.

## Reproduction and rollback

Follow the [11.4 commands](phase-11-context.md#reproduction-and-rollback)
with fresh output. Use the pinned 11.1 directory for the rules and same-path
controls. For phase11_baseline.py use the matched 11.5 compiler as reference.
Run the additional comparison separately.

```sh
python3 -B tests/harness/phase11_diagnostics.py --reference "$PREVIOUS" --candidate "$CANDIDATE" --save "$D/cli"
```

On Windows use Python and the two vo4c.exe files under
tiny/phase11/context6/windows and tiny/phase11/context7/windows. Candidate
results are in context7 under probe1, rules1, cli1, compare and parity.
On POSIX use the install directories under ~/vo4-baselines/11.5-source1
and ~/vo4-baselines/11.6-diag001. Run sanitizers and macOS leaks separately
from timing. For rollback select the complete retained 11.5 installation
after comparing both reference hashes with the [11.5 record](phase-11-source.json).
Preserve the input and failure logs.
