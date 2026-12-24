# Phase 11.16 — Reusable analysis

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**Status — complete.**

## Public analysis API

`compiler/include/compiler.h` now exposes an opaque
`Vo4AnalysisContext`, source overrides, and an owned `Vo4AnalysisResult`.
The implementation is in `compiler/src/core/analysis.c`; it reuses the
existing check-only compiler path rather than duplicating parser or semantic
decisions.

- `vo4_analysis_create` creates a caller-owned context.
- `vo4_analysis_override_source` replaces the in-memory text for an exact
  project source path. The path, module name, package scope, and identity are
  not changed. The supplied source array and text are never modified.
- `vo4_analysis_reset` releases all overrides and leaves the context reusable.
- `vo4_analysis_destroy` releases the context and all overrides.
- `vo4_analysis_analyze` creates a fresh compiler invocation for each query.
  It never emits C, runs a native compiler or linker, mutates a package, or
  executes the program.
- `vo4_analysis_result_destroy` releases copied diagnostic and symbol data.
  Results are independent of the context lifetime and remain valid after
  context reset or destruction until explicitly destroyed.

The result contains bounded structured diagnostics (ID, severity, primary,
declaration and origin spans, source identity, byte ranges and message) and
dot-free structured symbol records for resolved functions, methods, classes,
interfaces, structs, enums, flags and fields, including name, kind, type,
owner, source path and range. The snapshot is a read-only projection; it
does not transfer ownership or turn a resolved expression into a new type
question.

## Invalidation and cancellation

There is no persistent semantic state between queries. Every query owns its
compiler arena and borrows the context's override strings only for the
synchronous call. A rejection, failed query, `reset`, or context destruction
therefore cannot leave a stale symbol, diagnostic, or source pointer.

Queries are synchronous. Callers can cancel between queries by discarding
the result and resetting the context; mid-query cancellation is not exposed
by this C API. Project closure is explicit through context destruction, and
the probe verifies that closing the context leaves all tracked allocations
at zero.

## Check-only boundary

The check path uses the same front end, specialization, validation, effect
and ownership rules as an ordinary build. Native/target-header validation,
native compilation, linking, and program execution are not performed. Those
checks still require the ordinary driver path; the API reports a successful
analysis as a language decision, not as proof that a native artifact links.

`vo4c check` was reviewed separately. This phase exposes the process-local
API first; no new command-line subcommand is added because package/target
selection and the mixed native-check boundary need their own interface
decision. The existing check-only source path remains the single language
validator behind both APIs.

## Verification

`tests/fixtures/analysis_probe.c` is compiled by
`tests/harness/phase11_context.py` with the allocation probe and runs:

- three repeated successful analyses of one context;
- structured diagnostics for an invalid query, including path and message;
- an in-memory path override producing a changed symbol set without mutating
  the caller's source;
- reset restoring the original diagnostic exactly;
- post-rejection and post-destruction context closure;
- a symbol result read after its context was destroyed;
- zero final tracked bytes.

The Windows probe passed with the tracked allocator (`final 0`), and its
rejected query produced the same first diagnostic as the ordinary CLI build.
WSL and macOS compiler builds passed. Architecture audit passed with
**258 inputs, 5,171 dependencies and 666 policy entries**. See
[phase-11-analysis.json](phase-11-analysis.json).
