# Phase 19 — Practical C interoperability baseline

> **Historical record.** See the [roadmap](../../roadmap.md#phase-19--practical-c-interoperability)
> for progress and the [ordered reply rules](../../language/syntax.md#ordered-synchronous-replies)
> for current behavior.

## Iteration and buffers

The baseline uses the Phase 18 working tree, including changes after
`3698a9bc`. Run the [project control](../../../tests/harness/native_practical_tests.py)
with the pre-change compiler after the quick tier.

```text
python -B tests/harness/native_practical_tests.py --compiler dist/meo.exe --baseline
```

| Host | Ordinary sum | Ordered reply | 65,536-byte snapshot peak | Final tracked bytes |
| --- | ---: | --- | ---: | ---: |
| Windows x64 | 42 | Rejected on line 5 | 98,816 | 0 |
| Linux x64 through WSL | 42 | Rejected on line 5 | 98,816 | 0 |

Check, build and LSP agreed on the loop diagnostic and the previous
executable survived rejection. The frame control writes through a
16-byte native view and passes its backing buffer to a synchronous
read-only C import. In the other direction C supplies 65,536 bytes to
a copied list callback. The peak includes the whole tracked program.
Both hosts denied all 30 observed allocation sites once and persistently.
The normal run recorded one acquisition, one release and no pending work.

### Work and lifetime analysis

For the proposed first loop subset, a handler with L sequential loop sites
over scalar snapshots admitted at most N entries each can visit at most
L × N elements. Branches can reduce that bound. This proof requires
rejecting nested iteration, open-ended loops and loops reachable through
helpers, including a handler also used as a helper. Acyclic calls still
have a cost per visit. This bound covers visits, not elapsed time.
Keep the input owner live through iterator cleanup. Dispose of body locals
on every exit before committing a successful answer.

Existing [outbound buffer arguments](../../language/syntax.md#synchronous-native-buffer-arguments)
borrow Meo-owned bytes. Existing [views](../../language/syntax.md#bounded-native-views)
check a backing identity and epoch. A C-owned range has neither guarantee.
A scoped incoming borrow would need provider stability until dispatch
ends, checked byte offsets, no writable aliases and no reachable handle
after exit. C remains responsible for release, including after rejection.
Use an explicit copy for data that must outlive dispatch.

## Review evidence

| Evidence | Safe to derive from inspection | Requires provider review |
| --- | --- | --- |
| Function prototype | Parameter order, C type, pointer depth, qualifiers | Failure status, blocking and thread affinity |
| Buffer | Pointer and integer types, explicit array bounds | Which count applies, byte units, readable extent, stability and retention |
| Object | Declared type, target size and alignment when complete | Allocation owner, transfer point, destructor and expiry |
| Callback | Function pointer prototype and parameter order | Delivery thread, reentry, cancellation, final access and acknowledgement |

The existing [review validator](../../../scripts/native_contracts.py)
ties decisions to the inspection digest. A proposed draft can populate
scalar and void slots. Leave pointer semantics and call policies unresolved
until an author supplies them. A changed provider or target requires a
fresh inspection. A changed release policy also affects dependent owners.

## Author workload

Windows x64 and WSL Linux x64 passed the installed author and independent
consumer runs. The decision counts and both GUI frame hashes agreed.
SQLite returned 42 with zero final SQLite bytes. LVGL delivered eight
events, rejected the ninth and closed with zero live registrations.
Both hosts rejected 33 invalid contracts. The standalone Linux lifetime
control also passed ASan, UBSan and leak detection. macOS was not run.

The [installed workflow](../../../tests/harness/native_bind_tests.py)
counts leaf values under functions and shared rules once per review file.
Array positions count individually. The inspection digest, schema version
and generated declarations are excluded. These are reproducible counts
of supplied values. A package recipe can supply many of them automatically,
so the counts cannot establish time saved or the number of manual edits.

| Input | Function decisions | Supplied values | Native work in the original sample |
| --- | ---: | ---: | --- |
| Meter | 1 | 4 | One tiny C provider |
| SQLite | 10 | 91 | [Zero handwritten binding lines](../phase-15/generated-packages.md) |
| Nuklear | 21 | 182 | [231 provider and renderer lines](../phase-15/nuklear.md) |
| LVGL | 10 | 59 | [340 provider lines and a 15-line header](../phase-15/lvgl.md) |

Each pinned package uses three author commands for the first successful
publication, namely sample, review and generate-package. The harness
relocates the source and repeats review and generation. It deliberately
rejects a stale review and checks that the prior image survives. The
meter control separately exercises failed allocation and interrupted
publication. These injected failures are separate from author mistakes.

The [test-only draft prototype](../../../tests/harness/native_author_tests.py)
derives three value slots for a two-argument integer addition. Its three
call policies remain unresolved. The existing validator rejects the
unfinished draft. A pointer result and a registered callback parameter
also remain unresolved. No draft command is installed at this stage.

```text
python -B tests/harness/native_author_tests.py --compiler dist/meo.exe
python -B tests/harness/native_bind_tests.py --compiler dist/meo.exe --inputs dist --report dist/phase19/author-before.json
```

## Implementation and verification

The approved scope uses existing `for ... in` over a direct primitive
list input, `borrow bytes` with a `const NativeView` parameter, and
`meo-bind draft REPORT NEW_DECISIONS`. No new global keywords, thread
entry mechanisms or retained handles are needed. The compiler verifies
each handler and its direct helper graph, and uses ordinary loop lowering.
Only direct receivers can read a borrowed descriptor. No subview,
forwarding, output, capture or writable alias operation is provided.
The external provider must guarantee actual extent and stability. An
invalid index sets the stop flag without reading memory. The dispatch
boundary discards private results and staged edits before returning to C.

### Reproduction

Run the quick tier and the following commands in order on each host.
Use the installed compiler and sibling author tool. The optional
`--sanitize` argument on the practical harness requires POSIX Clang.

```text
python -B tests/harness/labeled_loop_tests.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/harness/native_bind_matrix.py --compiler dist/meo.exe --inputs dist --output dist/phase19/matrix practical ordered-replies advanced-replies reply-text delivery
python -B tests/harness/native_author_tests.py --compiler dist/meo.exe
python -B tests/harness/native_bind_tests.py --compiler dist/meo.exe --inputs dist --report dist/phase19/author-after.json
```

The [project harness](../../../tests/harness/native_practical_tests.py)
uses ordinary and callback sums, sequential labeled jumps, early return,
late throw, 0/1/1,024/1,025 counts, forbidden loops, helper iteration
and writes. It checks diagnostics in check, build and LSP and runs the
repaired project. The byte cases include null, empty, last byte,
one-past-end, oversized lengths, output overlap and wrong tickets.
The [checkpoint control](../../../tests/fixtures/reply19/stop.c) injects
nested entry and cancellation after the generated handler prepares its
answer. It requires an unchanged output sentinel and unchanged receiver,
balanced destruction, no pending callback and zero live tracked storage.
The existing ordered controls cover checked overflow, invalid Unicode,
private buffer lengths and first and second chunk cancellation.

### Author results

| Recipe | Original decision values | Matching draft values | Remaining values |
| --- | ---: | ---: | ---: |
| Meter | 4 | 1 | 3 |
| SQLite | 91 | 12 | 79 |
| Nuklear | 182 | 28 | 154 |
| LVGL | 59 | 12 | 47 |

These counts compare leaf values at the same paths in the pinned
recipes. They do not count keystrokes or estimate time saved. The meter
test fills the three remaining promises and uses the resulting file.
The three larger recipes already supply their own decisions, so the
extra draft command is a comparison only. They still need three commands,
zero manual corrections and the same native adapters and C line counts
as before. Their original decisions remain authoritative. Deliberate
faults are counted separately from a successful first publication.

For a new header use the [worked example](../../guides/native-review.md#from-inspection-to-a-scalar-binding).
Read the inspection declarations for source positions and candidate
status. The draft contains only existing review fields. Missing or
unsupported symbols have empty decisions and ambiguous slots carry `?`.
Use review-diff to compare inputs and invalidate dependent contracts.
A new inspection never silently reuses an old approval. Draft publication
links a complete sibling file into a new path. An existing target or a
filesystem without hard links fails safely. The installed and reference
commands share the same translated contract rules.

### Host measurements

One instrumented observation per case in the installed workflow.
Times are nanoseconds including instrumentation and timer overhead.
The direct C control sums the same two elements or reads the first
byte. Values below timer resolution are shown as <1 tick. Stack is the
largest sampled displacement from the provider's local answer to an
instrumented function entry, in bytes. This is a diagnostic estimate,
not an ABI limit or a performance guarantee. Sanitizer runs are excluded
from measurements because their stack placement differs.

| Host | Sum C / dispatch | Copy 16 / 65,536 | Borrow 16 / 65,536 | Stack sum / copy / borrow |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 1,000 / 18,200 | 10,400 / 3,567,800 | 1,700 / 2,700 | 2,520 / 2,624 / 2,112 |
| Linux x64 WSL | 130 / 36,488 | 8,786 / 3,866,095 | 1,333 / 1,503 | 2,176 / 2,288 / 1,744 |
| Experimental macOS arm64 | <1 tick / 8,000 | 6,000 / 2,329,000 | 2,000 / 1,000 | 2,416 / 2,512 / 1,984 |

The following whole-program allocation results agreed across hosts.
Copied bytes count logical element payload, excluding allocator growth.
The borrowed descriptor is a stack local initialized from the original
pointer and length. The probe checks that initialization in emitted C
and constant tracked peaks at both sizes.

| Operation | Payload copied | Allocation attempts | Peak bytes | Final bytes |
| --- | ---: | ---: | ---: | ---: |
| Sum two int64 values | 16 | 12 | 272 | 0 |
| Copy 16 | 16 | 18 | 592 | 0 |
| Copy 65,536 | 65,536 | 30 | 98,816 | 0 |
| Borrow 16 or 65,536 | 0 | 13 | 520 | 0 |

Each observed allocation was denied once and persistently. Normal
runs recorded one acquisition, one release and no pending work. Quick
negative controls detected an intentional leak and preserved the
previous build. Ordinary labeled loops passed 77 allocation failures
per host. The practical, ordered, advanced, text and delivery suites
passed sequentially on Windows x64, WSL Linux x64 and experimental
macOS arm64. Linux and Mac practical probes passed ASan and UBSan.
Only Linux enabled LeakSanitizer. Windows used the allocation probe.
Mac packaging used the actual compiler from `xcrun --find clang`.
No live TCP, stress, interactive GUI or 10.10 reruns were performed.

On all three hosts the installed tool and reference agreed on draft
contents. The 33 invalid author contracts were rejected. Interrupted
publication and allocation denial preserved existing images and left
zero reported tables, children and directories. Independent relocated
consumers ran without Python on the author PATH. SQLite returned 42
and ended with zero SQLite bytes. Nuklear and LVGL matched the baseline
RGB hashes. LVGL delivered eight events, rejected the ninth and closed
with zero live registrations. Temporary POSIX workspaces were removed.
