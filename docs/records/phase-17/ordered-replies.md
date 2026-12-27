# Phase 17 — Ordered synchronous callbacks

> **Historical record.** See the [language rules](../../language/syntax.md#ordered-synchronous-replies),
> [C ABI](../../language/io-and-native.md#ordered-reply-abi) and
> [author guide](../../guides/native-review.md#generate-an-ordered-synchronous-reply)
> for current contracts.

## Decisions and reproductions

The [baseline](../../../tests/harness/native_ordered_reply_tests.py) used
revision `73fc1b8c`. A created project could build the starter executable.
The two-input comparator then failed on line 2 in check, build and LSP
on all three hosts. The first diagnostic required fixed-width integer,
Boolean, floating-point or Unicode scalar types. The executable survived.
The old forms required a single scalar seed, a matching callback input
and a provider result of the callback answer type. The SQLite control
returned 42. All 144 typed scalar pairs worked.

The approved [provider header](../../../tests/fixtures/reply17/provider.h),
[Meo project](../../../tests/fixtures/reply17/main.meo), independent
[C client](../../../tests/fixtures/reply17/reference.c) and
[provider unit](../../../tests/fixtures/reply17/provider.c) exercise the
following choices.

| Step | Supported case and reason for the boundary |
| --- | --- |
| 17.1 | A provider with one seed computes the second operand. It calls a Boolean comparator in both orders and returns its own integer result. Fixed positional groups let Clang check each slot. A second provider takes four staged expressions. A throw from the last expression prevents native entry. |
| 17.2 | A point is passed by value. A larger box embeds the point and two fixed fields. The handler updates its local copy and can throw after writing the last field. The caller retains its previous answer on failure. Clang verifies the mapped layout. Only complete pointer-free external records up to 4 KiB qualify. Handwritten imports can map a typedef. Author generation needs an identifiable record tag. Ordinary Meo structs and pointer graphs need adapters. |
| 17.3 | A predicate reads copied text. A replacement returns an independent value. A bounded caller buffer allows commit after the exit checkpoint without a second call or a sink transaction. A short buffer reports stop and leaves both outputs intact. A successful 524,288-byte echo consumes exactly 1 MiB with its input. One more input byte in that echo exceeds the combined limit. |
| 17.4 | The list needs count and indexing, the map needs lookup and the set needs membership. Byte views cannot supply independently owned typed snapshots with duplicate checks. Each input has at most 1,024 entries. Four maps bound raw payload at 65,536 bytes. Meo owns the extra collection bookkeeping. Keys and values are plain int64, so there is no allocation between copying a key and copying its value. Failure during insertion retires the whole partial owner. No container results, nested graphs, string elements or user hashing. |
| 17.5 | The existing owner controls lifetime. Each registration gives C an opaque number distinct from its ticket. A matching ID resolves to a weak observation. Replacing an embedded child expires an old observation even when the replacement occupies the same logical field. Invalid IDs stop before the handler. Native resource transfer and object promotion are outside this contract. |

## Acquisition and release ledger

| State | Acquisition, last use and cleanup |
| --- | --- |
| Compiler | Invocation-owned slots keep their declaration tokens. Analysis checks each reachable helper for its calling mode. A valid, invalid, valid sequence in one LSP process closes each document and clears diagnostics. |
| Provider arguments | Evaluate in source order. Weak argument controls are tracked as acquired. Unwind earlier arguments if a later expression fails. Provider seeds and its result are scalars or call-only IDs on input, and a scalar on return. |
| Ticket and IDs | At most four registration slots live in the typed call frame. There is no table growth or heap capacity to fail. Allocation faults exercise actual weak control creation. The shared serial refuses wrap. Clearing the active scope invalidates all lookup authority before argument cleanup or propagation. |
| Input records and text | C passes records by value and keeps source text readable through copying. Rebuild declared fields and validate Unicode. Track each materialized string immediately. A later rejection or unwind releases earlier copies. No NUL terminator or normalization is assumed. |
| Collections | C supplies stable typed arrays. Validate counts, alignment, ranges and matching map lengths first. Track each new owner before filling it, then track the weak parameter. Retire weak controls and owners in reverse order at dispatch exit. Empty input is a real snapshot. |
| Handler and answer | Named verified functions run on the original task and thread under the existing guard. Private output survives the exit checkpoint. The entry releases a staged text answer after publication or discard. The provider owns destination storage throughout. Input may overlap the destination once copied. Bytes and the written count must be disjoint. |
| Stop, exception and cancellation | Guard failures on the active call prevent another invocation. A foreign or stale ticket has no authority. The [checkpoint probe](../../../tests/fixtures/reply17/checkpoint.c) forces nested entry and cancellation after staging an owned answer. C finishes cleanup before pending failure propagation. The [accounting probe](../../../tests/fixtures/reply17/account.c) checks the active scope, tracked bytes and provider ledger at exit. |

A native author must review readable and writable extents, actual thread
behavior, absence of retention or forwarding, and native cleanup. A
prototype cannot prove those facts. Provider counters measure the test
implementation. They cannot account for arbitrary third-party allocations.

## Reproduction

Follow the [installation guide](../../guides/installation.md). Use the
same test sources with the baseline executable and the current compiler.
Run the baseline command only against the baseline executable. Set
`CC` to the host Clang, `INPUTS` to the pinned vendor directory, and
build the matching standalone author beside the new compiler. Use a
separate output directory for each host.

```sh
python -B tests/harness/native_ordered_reply_tests.py --compiler "$OLD" --baseline --report old.json
python -B tests/harness/run_quick.py --compiler "$MEO" --cc "$CC" --evidence quick
python -B tests/harness/native_ordered_reply_tests.py --compiler "$MEO" --report new.json
python -B tests/harness/native_bind_tests.py --compiler "$MEO" --inputs "$INPUTS" --report installed.json
python -B tests/harness/native_bind_matrix.py --compiler "$MEO" --inputs "$INPUTS" --output matrix
python -B tests/harness/check_architecture.py
python -B scripts/check_docs.py
```

Use `--sanitize` with the focused suite on Linux and macOS. The installed
matrix sets `MEO_TEST_AUTHOR` itself. The Python path and installed tool
each inspect, review and generate a package, compare files and source
mappings to the reference renderer, and build a separate consumer.
The broader installed test covers interrupted publication, offline use
and recovery. The quick tier, installed workflow and matrix run serially.

## Three-host results

All three hosts passed the independent C control, CLI release and debug
runs, LSP close and reopen, installed author and reference paths, quick
tier, installed consumer workflow and all 15 compatibility groups.
Each generated package had eight callback imports and one status query.
The [measurements](ordered-replies.json) include the 21 first diagnostics
and lines, original bridge spellings and counters. Check and build agreed
on the first error, and LSP highlighted the corresponding source line.
Four header edits failed without replacing the executable. Five changed
review decisions and nested layout drift preserved the package and
approval. The separate installed tests exercised publication interruption
and recovery.

| Host | Runtime instrumentation on focused probes | Attempts per mode | Opens / releases | Peak / final bytes | Pending |
| --- | --- | ---: | ---: | ---: | ---: |
| Windows x64 | Allocation and resource counters | 153 | 38 / 38 | 2,097,369 / 0 | 0 |
| WSL Linux x64 | Counters, ASan, UBSan and LSan | 153 | 38 / 38 | 2,097,369 / 0 | 0 |
| macOS arm64, experimental | Counters, ASan and UBSan | 153 | 38 / 38 | 2,097,369 / 0 | 0 |

Each allocation attempt was denied once, then denied persistently from
that point onward in another process. The sweep uses smaller maps and
sets to cover construction failures. CLI release and debug run the full
1,024-entry map and set case. Lists reach 1,024 in both. The 1 MiB text
limit counts bytes crossing the boundary. Peak storage also includes
independent local copies, scratch capacity and runtime state. Each
checkpoint run closed three calls, observed one cancellation and finished
with zero tracked bytes. Invalid Unicode and integer overflow left the
answer sentinel intact and propagated after native cleanup.

### Size and timing observations

| Host | Scalar control C bytes before / after | SQLite control C bytes before / after | Ordered C bytes | Ordered emission ms | Project build ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 256,433 / 257,644 | 259,125 / 260,336 | 385,965 | 1,719.58 | 1,941.32 |
| WSL Linux x64 | 255,525 / 256,992 | 258,101 / 259,568 | 383,923 | 497.19 | 525.81 |
| macOS arm64 | 257,237 / 258,448 | 260,021 / 261,232 | 387,875 | 208.81 | 170.75 |

The legacy control signatures matched the baseline. The ordered test
emits eight typed bridges. Its C measurement is for the fault-probe
program. The build column times the first full CLI release build with
a separate provider unit. These are individual wall-clock observations
with different workloads, paths and machine conditions. The old compiler
rejected the ordered program, so it has no comparable successful build
time. The previous scalar control still passed 144 pairs, 21 negative
cases and 11 allocation attempts per mode. SQLite cleanup remained
balanced with 14 ordinary and 18 task allocation attempts per mode.

The final Linux scalar control took 1,003.96 ms against a 314.77 ms
baseline. Three further sequential emissions took 994.41, 333.89 and
328.52 ms. The corresponding SQLite times were 282.87, 283.03 and
289.23 ms. The first-run delay varied. These observations do not
isolate its cause or establish a steady-state regression.

### Retests and exclusions

On WSL the pre-existing event rollback test restored a CRLF header
through text I/O, changing its bytes. Restoring the original bytes made
the unchanged hash assertion pass on Linux, Windows and macOS.
The optional repeat using an archived LVGL package was skipped. Each
installed workflow used the freshly generated package to deliver eight
events, reject the ninth and close with zero live queue entries.
Linux ASan reports limited support for coroutine context switching.
The macOS harness disables leak detection. Windows used counters without
sanitizers. No focused desktop input, live TCP, stress suite or Phase
10.10 rerun was included.
