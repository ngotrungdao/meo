# 11.14 — Readable runtime sources

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## Inventory and representation

[embed_runtime.py](../../../scripts/embed_runtime.py) owns regeneration. Readable
C fragments live under `runtime/<family>/<stem>/NN_<array>.inc`.
Ordering is encoded by the filename prefix; generated headers retain their
original include guards and emit the same adjacent C string literals.

| Family | Headers | Arrays |
| --- | ---: | ---: |
| `memory` | 2 | 3 |
| `exceptions` | 1 | 1 |
| `collections` | 2 | 4 |
| `concurrency` | 4 | 7 |
| `async` | 4 | 5 |
| `platform` | 2 | 2 |
| **Total** | **15** | **22** |

### 11.14.6 — Restructured source layout

The compiler source tree now reflects the Section 3 responsibility groups:

- `compiler/src/core` — compiler entry and module loading
- `compiler/src/source` — source identities and ranges
- `compiler/src/frontend`, `compiler/src/sema`
- `compiler/src/symbols`, `compiler/src/types`
- `compiler/src/ownership` — resource-flow decisions
- `compiler/src/effects` — effects, initialization and typed-program trace
- `compiler/src/lowering` — evaluated expression/statement/body lowering
- `compiler/src/codegen/c` — C representation, declarations, ABI adapters and runtime selection
- `runtime/{memory,exceptions,collections,concurrency,async,platform}` — readable runtime fragments
- `driver/{cli,host,native,target,toolchain,common}` — existing driver families

Headers for the generated runtime arrays live beside their readable sources
under `runtime/<family>/`, so emission paths and public symbols are unchanged.
Public API headers remain under `compiler/include`. All source lists, include
paths, probe inputs and architecture owners were updated; no public symbol was
renamed. Windows, WSL and macOS builds passed after the move, and the same
four emitted C files remained byte-identical.

### 11.14.7 — Follow-up: top-level runtime and driver

The follow-up closed the remaining independence gaps:

- `driver/` is now a top-level component rather than living inside
  `compiler/src`. Its `cli/common/host/native/target/toolchain` families and
  all build/test path references were updated together.
- All runtime headers, including generated family headers, `socket_pilot.h`
  and `string_sink_runtime.h`, now live under
  `runtime/{memory,exceptions,collections,concurrency,async,platform}`.
  `compiler/runtime` no longer exists. The generator writes each header next
  to its readable source family.
- `compiler_context.h` now lives at `compiler/src/core/context/`.
- Architecture inputs also scan the top-level runtime and driver trees, so
  runtime independence is enforced rather than merely described.
- Public `compiler/include` headers and standard-library packages remain in
  their required locations. `tools/` remains a future Phase 12 tree; AST
  declarations still share the core representation header as allowed for a
  logical, similar layout rather than a forced file split.

Windows, WSL and macOS builds passed; the runtime generator check and
architecture audit passed on all three; the compiler context probe (including
allocation-failure cleanup), runtime harness, focused runtime case and four
byte-identical C comparisons passed after the final move.

The fragments retain their `#ifdef` feature guards, includes, substitutions
and conditional ordering verbatim. Only the outer embedded-array wrapper is
generated. `process_runtime.h` is the single-array pilot; every other family
was expanded only after all 22 decoded arrays matched the previous bytes.
`socket_pilot.h` was already readable C and is not embedded.
`string_sink_runtime.h` remains the declaration bridge generated from the
public `vo4_string_sink.h`, its one editable declaration source.

## Checks and rollback

`python scripts/embed_runtime.py --check` verifies freshness. The harness
[phase11_runtime.py](../../../tests/harness/phase11_runtime.py) runs that check
and re-emits `phase96_scalar`, `static_atomic`, `suspend_proofs` and
`suspension_cleanup`; all four remained byte-identical to the 11.13 baseline.
Windows, WSL and macOS builds and generator checks passed; architecture
passed 254 inputs, 5,150 dependencies and 662 policy entries. No runtime
structure or allocation path changed.

Rollback one family by restoring its generated header from the previous
revision and removing its `runtime/<family>/<stem>` directory, or
edit the `.inc` fragment and run the generator. The generated header banner
identifies its source family and must not be edited directly.
[Measurements](phase-11-runtime.json).
