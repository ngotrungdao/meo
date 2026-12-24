# Mach-O LLD trace input-open blocker

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

`ld64.lld -t` is **not** a complete log of input path opens. Do not use a
successful trace/map allowlist check to certify reexport closure or input
identity. The static source pipeline remains blocked; this investigation does
not enable it or add a production trace validator.

## Executable counterexample

On Apple Silicon, run:

```sh
python3 tests/harness/run_macos_lld_trace_audit.py \
  --lld "$HOME/Desktop/vo4-llvm-prototype-06csvgee/llvm/bin/ld64.lld"
```

Optional `--cc` and `--sdk` select the fixture compiler and installed SDK.
The audit only creates and removes its own `/tmp` directories. It copies SDK
bytes without modifying the SDK, existing checkouts, or linker installation.
It bounds stdout and stderr separately, child file sizes and wall time, kills
the owned process group on capture failure, and checks its capture failure
paths. It never extracts reproducer archives to disk. This runner is test
infrastructure, not a filesystem sandbox or a production linking helper.

Confirmed with LLD 23.1.5, revision
`392dfff97d29b59d77e5cac6d4b6ef2585fe7117`, and the installed SDK's 40-document
TAPI v4 `libSystem.tbd`:

1. A direct `-Z -syslibroot <empty-directory>` executable link reports the
   ordinary object plus 40 embedded SDK documents. The executable runs.
2. Link the same SDK bytes through `/dev/fd/N`: all 40 documents are reported
   as the **same** `/dev/fd/N` line, without install names.
3. Use a canonical absolute pathname for a copied SDK stub. Create an external
   symlink to that same stub and prepend its absolute pathname as an additional
   entry in the top document's reexport list; no embedded document is replaced.
   Link again with the same empty root, capturing `-t`, `-map`, stderr, exit
   status, and `--reproduce=<tar>`.
   **The trace and map are byte-for-byte identical to the baseline.** The link
   exits 0 without diagnostics and the executable runs. Nevertheless, the
   reproducer contains an entry at `repro/<canonical absolute alias path without
   its leading slash>` with the complete, exact stub bytes (`repro` is the
   archive filename without `.tar`). Together with the source's read-before-cache
   behavior, this is evidence of a read without a corresponding trace/map
   record, not proof of arbitrary reproducer completeness.
4. An external `-L` stub overrides the matching embedded `libcache` document.
   An incompatible external stub and a missing embedded install-name match
   both fail with diagnostics.
5. A YAML double-quoted install name containing escaped newlines injects an
   unescaped, standalone `FORGED_TRACE_RECORD` line into successful `-t`
   output. Trace lines are not an escaped record format.

The script's `PASS negative audit` means these **blockers were reproduced**,
not that any link was certified. Unexpected behavior fails the script and
requires re-auditing the linker. The small SDK regex is only a fixture
recognizer; it is deliberately not exposed or represented as a TAPI parser.
Both maps are freshly generated and checked for the expected image path, arm64
architecture, fixture inputs, text and unwind sections, and a synthesized
compact unwind record after the main symbol before comparison. These
fixture-specific checks reject empty and selected truncated maps, including
truncation immediately after `_main`. Linker maps have no trusted end marker:
truncation after a complete required record can still pass. These checks are
not complete semantic or truncation verification.

## Source explanation

Review the exact installed revision, not just another LLVM release:

- [InputFiles.cpp](https://github.com/llvm/llvm-project/blob/392dfff97d29b59d77e5cac6d4b6ef2585fe7117/lld/MachO/InputFiles.cpp):
  `toString(InputFile *)` appends a TAPI install name only if the input name
  ends with `.tbd`; it does not escape names. The TAPI `DylibFile` constructor
  prints the trace. `findDylib` searches library/framework paths, roots, and
  expanded relative paths before embedded documents, then falls back to the
  install-name pathname. Its pathname `loadDylib` calls `readFile` **before**
  entering the dylib cache lookup.
- [DriverUtils.cpp](https://github.com/llvm/llvm-project/blob/392dfff97d29b59d77e5cac6d4b6ef2585fe7117/lld/MachO/DriverUtils.cpp):
  `loadDylib(MemoryBufferRef, ...)` can return an already-loaded dylib through
  its realpath cache without constructing another `DylibFile`, hence without
  printing another trace record.
- [TextStub.cpp](https://github.com/llvm/llvm-project/blob/392dfff97d29b59d77e5cac6d4b6ef2585fe7117/llvm/lib/TextAPI/TextStub.cpp):
  TAPI v4 documents retain the containing buffer's path. This explains the
  descriptor-name collapse.

The canonical path in step 3 matters. Using `/tmp` rather than `/private/tmp`
initially produced extra trace records: the canonical-path alias cache is not
populated until after recursive reexport processing. Retrying with a canonical
input path produces the hidden read. Merely trying one spelling misses this.

## Consequences and remaining work

There is no sound trace-only predicate that accepts the baseline observations
while rejecting the hidden external read in step 3: its proposed observations
are identical. Bounded capture, exact matching, rejecting stderr, and checking
exit status are necessary runner properties but do not repair that missing
information. A trace pathname is also not cryptographic or immutable identity.
Adding a trace parser or wiring it into the source static pipeline would give
an unsupported assurance, so no such production control was added.

The audit holds a descriptor for its initially empty root and checks its
device/inode and emptiness afterward. **These are only fixture sanity checks.**
Mode 0700, random names, and before/after checks do not exclude concurrent
same-UID modifications, transient entries, or path replacement. They must not
be promoted to an input isolation guarantee in a shared environment.

A future implementation needs a separate enforceable boundary, for example
audited operating-system denial of unapproved input reads, an appropriately
instrumented linker, or a formally bounded TAPI parser/canonicalizer that
eliminates uncontrolled path resolution while preserving required semantics.
Reproducer archives are useful evidence here, not a proposed production
replacement: no completeness or race-safety guarantee for them was established.
End-to-end immutable snapshots, implicit runtime inputs, provider witnesses,
final import/image checks, and publication still require integration.

## Recorded focused run

The updated path and map checks were also run in an isolated checkout with the
command above. They exited 0 with these additional results:

```text
PASS fixture map checks: selected truncations and wrong records rejected; complete-record truncation remains undetectable
PASS reproducer checks: wrong same-suffix path, wrong bytes, duplicate rejected
```

The linker counterexamples and remaining audit checks also passed as below.

On macOS 27.2.1 / SDK 27.2 / Apple Clang 21.0.0, in a newly created isolated
checkout, the audit command above exited 0 with:

```text
PASS bounded capture: stdout/stderr overflow, child/descendant timeout, exit/diagnostic, exec/allocation failure, artifact limit
PASS fixture map checks: empty, truncated, wrong header/input/symbol rejected
LLD 23.1.5 (https://github.com/llvm/llvm-project 392dfff97d29b59d77e5cac6d4b6ef2585fe7117)
PASS SDK: 40 embedded documents, executable ran
BLOCKER descriptor trace: 40 identical document records
BLOCKER external alias: status=0, stderr=empty, trace/map IDENTICAL; reproducer contains alias path and exact bytes; executable ran
PASS external override wins; incompatible override and missing document fail
BLOCKER hostile install-name: unescaped newline emits a forged trace line
PASS negative audit: trace-only input-open certification remains BLOCKED
```

Separately, the existing worktree's stream/map probe was compiled with:

```sh
/usr/bin/clang -std=c99 -g -O1 -fsanitize=address,undefined \
  -fno-omit-frame-pointer -Idriver \
  tests/fixtures/macos_stream_link_probe.c -o trace-stream-asan
```

With `ASAN_OPTIONS=detect_leaks=0:halt_on_error=1` and
`UBSAN_OPTIONS=halt_on_error=1`, 28 stream/map cases passed: `consume`, `partial`,
`early`, `missing`, `alloc`, `pipe1`, `pipe2`, `fork1`, `fork2`, `fork3`,
`pfcntl1`, `write1`, `close1`, `bad-slot`, `argv-zero`, `duplicate-slot`,
`null-data`, `map-large`, `map-limit`, `map-empty`, `map-bad-slot`, `map-read`,
`map-alloc1`, `map-alloc2`, `map-pipe`, `map-fork1`, `map-fork2`, `map-fork3`.
Eight strict map cases also passed: valid dynamic descriptor, allocation
failure, overlapping descriptors, missing descriptor, unknown descriptor,
duplicate descriptor, embedded NUL, and truncated output. Rejected maps left
selection unchanged. No ASan/UBSan findings occurred in these focused cases.
LeakSanitizer was disabled; the installed LLD itself was not sanitizer-built.
These checks do not certify reexport control. The isolated checkout and all
temporary test directories were removed; preexisting Mac paths were untouched.
