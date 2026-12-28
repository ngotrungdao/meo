# Phase 18 - Advanced callbacks

> **Historical record.** See the [language rules](../../language/syntax.md#ordered-synchronous-replies),
> [ABI](../../language/io-and-native.md#ordered-reply-abi) and
> [author workflow](../../guides/native-review.md#generate-an-ordered-synchronous-reply)
> for the current contract.

## Baseline and decisions

The baseline at `3698a9bc` rejected the fifth seed and fifth handler
argument independently. The first error was on line 2 in check, build
and LSP on Windows x64, Linux x64 through WSL and macOS arm64. Both old
executables survived. The [boundary test](../../../tests/harness/native_advanced_reply_tests.py)
uses `--baseline` with the old compiler and no such flag for the candidate.
The original [ordered case](../../../tests/harness/native_ordered_reply_tests.py)
and [scalar matrix](../../../tests/harness/native_scalar_reply_tests.py)
remain separate controls.

An expanded C argument costs one position, even when it belongs to a larger
logical slot. A list takes two positions, a map four. The maximum case
uses 30 seeds plus callback and ticket. Its callback takes a ticket,
30 inputs and one answer pointer. Swapping the last two values in C and
weighting the last input produces 463. The first excess slot is rejected.
A variadic entry would lose the exact order and type proof.

A direct record keeps its by-value prototype. Copying native values to
the heap after entry cannot remove ABI-mandated stack copies. The selected
bounds are 8,192 bytes per verified record and 20,480 bytes for direct
records together, including the answer. Use an explicit adapter for
larger records or unverified layouts. A read-only pointer adapter must
check its source and materialize a copy while the owner is live. A
copy-out adapter must stage the result before touching the given range.
The bridge's stack check is an estimate. Clang frame data excludes the
surrounding native application and unrelated user call depth.

The default allows 1 MiB of UTF-8 and 1,024 entries per array.
A dispatch with text records shares 1 MiB across descriptors, logical
record storage and copied bytes unless a different limit is specified. An
explicit request can share up to 16 MiB among text, descriptors, payloads
and answers and raise the per-array count to 65,536. The separate ID
registry lives for the entire call. Its native projection is bounded
across provider arrays. Runtime metadata and allocation capacity add
to the payload. Pulling complete scalar-aligned chunks keeps the working
set bounded. A provider that needs atomic delivery must also own a private
sink with an explicit commit. The [adapter](../../../tests/fixtures/reply18/provider.c)
backs up over continuation bytes, checks progress, stops on failure or
abort and commits at EOF. It never re-enters an active handler.

## Ownership and failure obligations

| Shape | Owner during use | Publication and last use |
| --- | --- | --- |
| Scalar, native record | Typed bridge frame | Rebuild members independently, commit one verified answer after the exit check |
| Strings and string lists | Dispatch scope | Copy stable UTF-8 bytes, including NUL. Initialize an empty tracked element before filling it. Release the partial prefix on failure |
| Plain text record lists | Tracked list owns each zeroed row before copying | Validate a whole number of groups. Copy each field in declaration order. Destroy partially filled rows through the ordinary struct destructor |
| Value lists, maps and sets | Tracked private collection | Copy in supplied order. Reject mismatched counts and duplicate keys or members. Drop the complete snapshot after use |
| Ragged scalar rows | Private outer list | Flat data plus a length vector. Validate the sum by subtraction. Transfer each fresh child from its temporary guard only after successful insertion |
| Weak and embedded sources | Caller retains the list and objects | Share only fresh ID numbers. Keep a tracked weak slot per occurrence, reject unregistered IDs and omit expired observations. Replacing an item never retargets its old ID |
| Private output | Bridge owns the destination, C owns the receiving buffers | Require a Boolean decision. Check lengths, capacities and non-overlap, stage separate arrays, then publish all bytes and the count after the checkpoint. Free scratch on both paths |
| Object selection | Existing individual weak registrations | Match by live target and declared class. Return only a current ID. Never promote, extract or duplicate an owner |
| Fresh embedded result | Calling Meo package | Validate value descriptions, then construct a new batch under the destination. Replace one whole subtree using ordinary checked replacement. A failed last constructor leaves the previous observers live |
| Method edit | Active reply | The log borrows an already tracked control, keys aliases by target and offset, stages scalar bytes and revalidates all targets before commit. Throw, rejection and cancellation discard edits |
| Scoped closure | Enclosing strong local | Only a directly initialized closure has a known body. Copy values at creation and recheck weak observations. C receives only a ticket. Closing the call invalidates further dispatch |
| Queued closure | Enclosing owner task | An explicit `NativeCallback` borrows an earlier local. No closure reaches the shared registration. Close disconnects the handler before asking the provider to stop. The native acknowledgement releases queue storage |

Float map keys, pointer graphs, arbitrary nested descriptors, strong
captures and implicit class copies remain invalid. Ordered handlers
cannot suspend or recursively invoke the provider. No managed address
or exception may leave the bridge. C must honor extents, alignment,
prototype, stable inputs, stop status and lifetime. Header checks alone
cannot establish those promises.

## Scheduling decisions

| Provider | Progress and shutdown |
| --- | --- |
| Immediate decision | C calls on the originating thread and task. A different thread, stale ticket, nested entry or wrong dispatch is refused before handler execution |
| Copied notification | The producer can post and continue. The task calls `dispatchAsync()`. Admission reserves a bounded queue, full or closed returns immediately and close discards unread work |
| Deferred operation | Use an explicit worker with a copied payload and unique request. The first completion or cancellation owns the decision. A late result must be discarded. Retire storage only after final native access |
| Blocking callback | Remains disabled. The worker could be waiting for its own queue, holding a lock needed by the consumer or sharing the only worker with a second isolate. Neither a timeout nor another logical isolate proves independent progress |

The wait model uses an edge from a waiter to the resource needed for
progress. The following three cycles have no runnable participant.

| Origin | Dependency cycle |
| --- | --- |
| Worker inside the provider | Worker waits for reply, reply needs the owner's queue, queue needs that worker |
| Provider holding its lock | Provider waits for handler, handler needs lock, provider retains lock until return |
| Second isolate on the same worker | First isolate waits for second isolate, second needs the sole worker, worker is blocked in the first |

The copied post removes the first wait. The owner drains admitted work
later. A timeout cannot retire memory while a native producer still has
access. The [barrier fixture](../../../tests/fixtures/events162/barriers.c)
pauses one producer after the writer claim. A competing post fails, the
other subscription delivers a message, and logical close detaches both
sessions. One charge remains until the paused worker returns and
acknowledges close. The worker then joins. This tests shutdown without
constructing an actual deadlock. The [queue tests](../../../tests/harness/native_event_queue_tests.py)
cover full admission and the [ordered tests](../../../tests/harness/native_ordered_reply_tests.py)
check that direct entry on a foreign thread fails without writing an answer.

A failed start must return quiescent. Successful registration requires one
stop and exactly one final acknowledgement after the last post. An
acknowledgement may arrive from a foreign thread after logical close.
No registry lock may span provider or handler code. The
[registration test](../../../tests/harness/native_event_registration_tests.py)
checks two owners, failed setup, cancellation, separate queue charges,
reverse acknowledgements and a competing producer. The
[deferred test](../../../tests/harness/native_deferred_tests.py) covers the
existing worker protocol. There is no general synchronous foreign-thread
API or new cross-isolate object transport.

## Reproduction

Use the current [installation guide](../../guides/installation.md).
Run the quick tier first and keep builds serialized. Substitute the
target's compiler path and a writable scratch directory. The installed
matrix selects `meo-bind` beside `meo`. The separate advanced harness
uses the reference author path by default. Use `--sanitize` only on POSIX
and `--dap` only when LLDB DAP is available.

```text
python -B tests/harness/native_advanced_reply_tests.py --compiler dist/meo.exe --report dist/phase18/new.json
python -B tests/harness/native_reply_text_tests.py --compiler dist/meo.exe --report dist/phase18/text.json
python -B tests/harness/native_reply_layout_tests.py --compiler dist/meo.exe --report dist/phase18/layout.json
python -B tests/harness/native_reply_lifetime_tests.py --compiler dist/meo.exe
python -B tests/harness/native_reply_tools_tests.py --compiler dist/meo.exe --dap
python -B tests/harness/native_bind_matrix.py --compiler dist/meo.exe --inputs dist --output dist/phase18/matrix
python -B tests/harness/native_bind_tests.py --compiler dist/meo.exe --inputs dist --report dist/phase18/installed.json
```

The [handwritten application](../../../tests/fixtures/reply18/main.meo),
[provider](../../../tests/fixtures/reply18/provider.h) and
[standalone control](../../../tests/fixtures/reply18/reference.c) are
synthetic. SQLite exercises synchronous decisions. Nuklear exercises
widget operations, text and rendering. LVGL exercises child lifetimes,
queued events and software pixels. These real package compatibility
checks do not imply that the libraries use every new ABI shape.

## Measurements

The table uses a single run of the final advanced probe on each host.
Compile and link measures Clang building the optimized accounting
executable including its provider. Meo emission is timed separately.
The harness uses a monotonic clock immediately around each of the 43
C calls to the reply function pointer. The mean includes copying, checks
and handler work. It mixes tiny scalar decisions with a whole-document
copy. The stack column measures a separate unoptimized run.

| Host | Emitted C bytes | Emission ms | Compile and link ms | Probe bytes | Provider ms | Callback total ms | Mean per call us | Stack span bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 535748 | 2189.96 | 1951.32 | 210432 | 15.558 | 15.553 | 361.70 | 75600 |
| WSL Linux x64 | 533010 | 788.34 | 2482.01 | 190520 | 9.520 | 9.512 | 221.21 | 67040 |
| macOS arm64 | 538210 | 325.33 | 615.43 | 186936 | 7.542 | 7.540 | 175.35 | 75600 |

The handwritten provider occupied 8,893 C bytes. The generated C and
headers occupied 3,022 bytes. The author workflow compared 17 reviewed
functions with the reference renderer. The installed Windows matrix ran
before the cursor-label fix. The rebuilt compiler repeated the focused
checks separately. The timing sample preceded the text-only record
extension. That extension has a separate workload below.

For the unchanged ordered workload, the emitted C grew by 13,737 bytes
on every host. The bridge now includes typed dispatch, row and output
validation, registration and transactional cleanup. The measured peak
remained 2,097,369 bytes with 153 allocation sites. Times in milliseconds
are single observations, sensitive to process startup and machine load.

| Host | Old build | New build | Old emit | New emit | 8 KiB record dispatch frame at `-O0` / `-O2` |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 2282.24 | 1882.52 | 2094.65 | 1647.57 | 49272 / 16456 |
| WSL Linux x64 | 552.77 | 542.92 | 475.83 | 515.35 | 41032 / 24600 |
| macOS arm64 | 168.20 | 175.15 | 213.58 | 214.51 | 49312 / 16464 |

The Clang measurements are bytes in a single generated function. They
exclude the caller and any handler it invokes. No platform-wide speed or
stack guarantee follows from this sample.

### Copied payloads and cleanup

| Exercised shape | Logical bytes for one successful dispatch | Failure control |
| --- | ---: | --- |
| Twelve scalar arrays | 63 | Invalid final Unicode scalar, with the prefix already acquired |
| Two points or two rectangles | 32 or 48 | Independent field edits, original data unchanged |
| Three string views | 48 descriptor bytes and 6 UTF-8 bytes | Embedded NUL, empty view, malformed final scalar |
| Three ragged rows | 24 flat and 24 length bytes | Short sum and maximum unsigned length |
| Byte list, map and set | 1042 | Extra entry, duplicate key and count overflow |
| Two class sources and three observations | 16 provider bytes and 24 echoed bytes | Duplicate targets, replacement, clearance, stale IDs |
| Two-element scalar list, set or map answer | 16, 16 or 32 | Refusal, throw, short capacity, overlap and output allocation denial |
| Whole-string echo | 2097154 | One excess input byte and unchanged written count |

Each host completed the handwritten CLI in debug and release, raw C
accounting, separate C control, reference generation, installed generation
and independent consumer. All 259 allocations were denied once and
persistently. Each normal run paired 41 acquisitions with 41 releases.
The peak was 3,147,257 tracked bytes and the final values were zero bytes
and zero pending entries. The negative control detected a deliberate leak.
A separate checkpoint probe cancelled with an answer and a scalar edit
staged. Rejected nested entry and cancellation preserved the old counter.
The [two-chunk probe](../../../tests/fixtures/reply17/checkpoint.c) also
cancelled at each of the two chunk boundaries on all three hosts. Four
providers closed, two cancellations were observed and zero bytes remained.

The [test ledger](../../../tests/fixtures/reply18/ledger.h) classifies
allocations at acquisition. It follows the same live slot through
non-LIFO release and checks blocks and bytes independently for every
kind, including during one-time and persistent failure. These cumulative
counts agreed on all three hosts.

| Kind | Blocks acquired and released | Bytes acquired and released |
| --- | ---: | ---: |
| Managed objects including 11 Person instances | 61 | 9616 |
| Weak controls | 57 | 3648 |
| Key entries | 8 | 352 |
| ID arrays containing 10 observation slots | 5 | 80 |
| Observation descriptors | 5 | 1120 |
| Staged output buffers | 5 | 72 |
| String buffers | 32 | 6291653 |
| List backing storage | 53 | 9236 |
| Remaining runtime allocations | 33 | 2677 |

The [observer](../../../tests/fixtures/reply18/observe.h) saw 170 weak
release calls, including nullable arguments. The 57 freed controls count
distinct allocations. The ten observation slots count list projections
only. Cross-call replay tested expiry separately. Three initialized
string fields reached three destructors, including the empty field.
Suppressing one destruction event in the observer produced exit code 98
even with zero live heap bytes. Clang function instrumentation samples
the deepest entry below provider start without sanitizer red zones.
This includes measurement overhead and omits uninstrumented system code.

The registration probe covered 60 sites in both modes and two native
failure points. Both sessions had three starts, three stops and three
acknowledgements. Seven channels were freed including one rejected start.
A separate competing producer test ended with zero workers, waiters,
pending entries and tracked bytes. The queue controls reached capacities
1, 4, 8 and 1,024. The eight-entry accounting run accepted 16 messages
over its lifetime. It delivered 12, merged two, discarded two, refused
five more and finished empty. The two-channel probe peaked at 889 tracked
bytes and the shutdown barrier at 1,992 bytes.

The initial 16 installed suites passed on each host. The final compiler
and author builds passed the quick tier and the additional text-record
suite on each host. The final builds also repeated the installed ordered
and advanced suites. All 17 installed case reports passed on each target
across these stages. The matrix
skipped an optional archived LVGL burst. Fresh offline installations
matched the pinned Nuklear and LVGL frames, delivered eight clicks, rejected
the ninth and closed with zero live entries. SQLite returned 42 with zero
final SQLite bytes. Linux ran ASan, UBSan and leak detection. macOS used
ASan and UBSan with leak detection disabled. Windows used allocation and
resource counters. These checks cannot prove foreign pointer extents,
retention promises or absence of leaks in uninstrumented vendor code.
No interactive desktop, stress, live TCP or 10.10 run was included.

### Text-only record verification

The [sample](../../../tests/fixtures/reply18_text/main.meo) and
[review](../../../tests/harness/native_reply_text_tests.py) use a plain
`Label` with two string fields. Both author paths generated the same
private struct from the pinned order. The provider passes four views for
two labels. The 168-byte limit covers 64 descriptor bytes, two 48-byte
records and eight UTF-8 bytes. A single extra byte fails. The provider
also sends an empty list, an incomplete group, excess and extreme
counts, a null nonempty view and malformed UTF-8 in the final field.
Rejected calls preserve the answer. Repeated pointers and embedded NUL
are valid. The C control, debug and release CLI and independent installed
consumer agreed on the result 42.

The [accounting probe](../../../tests/fixtures/reply18_text/account.c)
overwrites and frees the shared native source immediately after the last
append and before the first handler read. On all three hosts the handler
read the independent copies. The successful run recorded four copied
fields, eight provider acquisitions and releases, 22 row destructions
including local temporaries and 44 field releases. Peak tracked storage
was 568 bytes. Every one of the 31 allocation sites failed once and
persistently, including between copies. Each partial row went through
the ordinary destructor. No pending work or tracked bytes remained.
Invalid optional or non-string fields and a direct managed argument
failed check, build and LSP with previous executables intact. Invalid
review entries preserved the approved package and consumer.

The supported mapping is input-only. It excludes optional, nested, weak
and resource fields. A provider must supply the reviewed field order and
keep its actual ranges stable and readable through the copy. Identical
C view types cannot express or verify that semantic order.

### Editor and debugger

The [tools project](../../../tests/harness/native_reply_tools_tests.py)
repaired an invalid budget in a live LSP document, resolved the captured
handler's definition and hover, and showed the full ordered type and
limits in signature help. The [TextMate checks](../../../tests/harness/check_meo_editor.py)
also covered a function named `limits` outside the marker. Headless LLDB
DAP paused twice in the handler on every host, read answers 41 and 42,
rejected the previous pause's variables handle and resumed to termination.
The test did not automate a VS Code window. Linux used an isolated
extraction of Ubuntu LLDB 21.1.8 in the temporary test directory.
No system packages were installed.

### Target layouts and receiver lifetime

| Target and toolchain | Invoke | C entry | Dispatch | Nested copier | Optimized entry / dispatch |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows x64 build 26300, Clang 23.1.5, Python 3.15.2 | 264 | 20584 | 73848 | 16472 | 20552 / 36952 |
| Ubuntu 26.04.1 x64 under WSL, Clang 21.1.8, Python 3.14.4 | 248 | 20536 | 57448 | 12328 | 20520 / 36904 |
| macOS 27.2.1 arm64, Apple Clang 21.0.0, Python 3.9.6 | 272 | 20624 | 73936 | 16496 | 20560 / 36944 |

The [layout test](../../../tests/harness/native_reply_layout_tests.py)
uses two 8,192-byte arguments, each containing two 4,096-byte records.
The handler edits a 4,096-byte local and returns one record. The entry
holds one input group and a separate answer. The dispatch copies each
argument and rebuilds the result. The table reports per-function Clang
frames in bytes at `-O0` and the surviving entry and dispatch frames at
`-O2`. The compiler can merge or eliminate intermediate copies.
A second run used Clang function instrumentation to sample nested stack
depth from the provider, including the oversized adapter. The observed
spans at `-O0` and `-O2` were 132,176 and 116,048 bytes on Windows,
111,456 and 123,856 on Linux, and 132,288 and 144,496 on macOS. Optimization
can change inlining and stack slot reuse. The larger optimized samples
include provider locals and instrumentation. The uninstrumented entry
and dispatch sizes above show why a single frame is insufficient evidence
of total stack use.

The 20,480-byte aggregate passed in both modes. A 24,576-byte aggregate
failed at the source declaration. A shortened array plus a spare byte
preserved record size but failed at the changed field. Both failed builds
preserved the previous executable. Larger direct layouts remain rejected.

The separately compiled adapter received a 24,584-byte native record
containing a revision and three pairs. It selected two pairs, staged one
4,096-byte answer and copied it back into the overlapping first block
only on success. Null input, a one-byte short source, misalignment,
address overflow and a short destination all preserved the original
bytes. This is a provider-owned adapter. Its ability to verify the
actual readable extent still depends on the caller.

The [lifetime test](../../../tests/harness/native_reply_lifetime_tests.py)
used `--baseline` with the previous Mac compiler. A scalar field read
passed. A getter and an increment both failed at line 11. The candidate
on all three hosts revalidated the receiver after a later argument
replaced its parent-owned child. Duplicate weak entries disappeared,
a newly constructed child succeeded, and a corrupt final record scalar
and an overflowing increment both stopped before publishing an answer.
The probe covered 39 allocation sites in both modes, paired five provider
entries with five releases, peaked at 1,408 bytes and left zero tracked
bytes and pending work. Further checks used the same CLI after failure.
