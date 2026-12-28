# Phase 20 library evidence

> **Historical record.** See the [roadmap](../../roadmap.md#phase-20--standard-library-foundations-for-meo-bind)
> and [package contracts](../../guides/standard-foundations.md) for current scope.

## Command migration

Each row gives the reference owner in [tools/bind](../../../tools/bind),
the closest [Meo fixture](../../../tests/fixtures/phase20) and a Phase 21
acceptance case. The fixture exercises a slice of the command. None of
these commands has switched implementation. Preserve the existing release
until all rows pass on installed hosts.

| Command | Owner | Slice | Phase 21 parity case |
| --- | --- | --- | --- |
| draft | discovery rules | inspect | headers to inventory, reject duplicate names |
| sample | sample_data.py | recipes | pin and unpack all three archives, reject changed digest |
| inspect | inspect.cpp | inspect | multiple declarations, malformed Clang output |
| verify-constants | inspect.cpp | inspect | compare --finals byte for byte, stale header |
| review | review rules | release | full decision schema, missing guard |
| review-diff | main.cpp | release | classify changed and removed decisions |
| generate | bindings rules | recipes | emit checked wrappers, reject stale contract |
| generate-package | project.cpp | inspect | compile offline package with native units, conflict |
| generate-support | main.cpp | values | reproduce complete support header, invalid extension |
| pin | inventory.cpp | inspect | compare transitive hashes, detect replaced input |
| build | project.cpp | host | compare provider jobs and interrupted build |
| verify | providers.cpp | index | missing archive member and ABI mismatch |
| stage | publish.cpp | release | interrupt each image and pointer commit |
| verify-release | release.cpp | release | tampered receipt, archive or extra member |

[Command probes](../../../tests/harness/phase20_baseline.py) compare help,
each missing argument diagnostic, status, emitted bytes and workspace contents
on repeat. The header for Probe with two slots is 5,530 bytes with SHA-256
`f747adca3514ac9611d94f4eb8ced13b2bc14a510016e22b14d6d33482dde19b`.
The child ledger mutation checks the comparison logic only. A separate
descriptor control deliberately defers close, checks that the descriptor
is still open, then closes it and checks again. The
[installed suite](../../../tests/harness/native_bind_tests.py) supplies real
canvas, database and LVGL inputs, staged builds, offline consumers and
invalidation. Keep host-specific timings, executable sizes and paths separate.
Investigate repeatable time or memory increases before switching implementation.
Any changed output, missing diagnostic, leaked resource or lost publication
blocks substitution regardless of speed.

## Migration decisions

- Keep the approved Clang/LLD distribution. Use the installed executable
  path and explicit child arguments. Keep target selection, filtering,
  96 MiB stream budgets and archive eligibility in the tool.
- Prefer typed Meo functions over translating Python AST to another language.
  In [compile_rules.py](../../../tools/bind/compile_rules.py), types,
  discovery and records need checked numeric tokens and source locations.
  Contracts, resources, events, workers and calls need typed validation.
  Bindings, author and review need deterministic tables and emission.
  Replace skipped probe_types and layouts with compiler measurements,
  changes and signature with explicit review logic. Map locations, macros,
  identify, missing and bisect_right to source indexes, scans, lookups and
  upper bounds. Preserve ordered iteration, distinguish absence from null,
  and explicitly copy before mutation. A decimal shift covers powers of
  two. Remaining signed 128-bit expressions need separate range tests.
- Keep Python at development time for approved sample generation, rule
  compilation, vendoring and Unicode comparisons. Consumers receive data
  and compiled code. No author-supplied scripts execute in the Meo fixtures.
  Retain tomlc17 with its MIT notice and system digest libraries. Keep
  Windows system tar.exe and /usr/bin/tar on POSIX for sample extraction
  as in [samples.cpp](../../../tools/bind/samples.cpp). Retain those
  reviewed archive extraction tools while the package writer covers stored
  ZIP entries only.
- Use a bounded Meo JSON tree for selected declarations and explicit
  snapshots for output. The driver's JSON parser remains independent.
  TOML uses a private parser copy to avoid sharing symbols or ownership
  with the compiler. The package exposes values, never parser addresses.
  Keep manifest interpretation in the driver.

## Reproduction

Run the quick tier, then these commands sequentially using the installed
compiler and its sibling author tool. Substitute the installed path on POSIX.

```text
python scripts/sync_toml.py --check
python tests/harness/phase20_baseline.py --compiler dist/meo.exe --report dist/phase20/baseline.json
python tests/harness/phase20_tests.py --compiler dist/meo.exe
python -B tests/harness/check_architecture.py
python scripts/check_docs.py
```

Use the [Phase 19 suites](../phase-19/practical-interop.md#reproduction)
for the reference. The allocation harness denies each observed allocation
once and persistently in the values, documents, archive and lifetime probes.
The boundaries project also runs both denial modes. The other installed
projects exercise integration and targeted native failures.

## Measurements

All sizes in this table are bytes. Each sample time is one clean build
in milliseconds in canvas, SQLite and LVGL order. These are observations,
not a performance guarantee. The author column measures the C++ executable.

| Host | Author | Sample builds | Whole AST peak | Filtered peak | Lifetime probe peak |
| --- | ---: | --- | ---: | ---: | ---: |
| Windows x64 | 5,615,616 | 2482 / 3809 / 3264 | 57,980 | 16,991 | 197,544 |
| WSL Linux x64 | 3,730,936 | 1269 / 777 / 1024 | 59,420 | 17,008 | 131,818 |
| macOS arm64 experimental | 3,547,992 | 355 / 346 / 439 | 506,880 | 16,974 | 132,286 |

Each host returned to zero tracked bytes. Successful allocation counts
were 96 for values, 658 for documents, 209 for archive and 101 for
boundaries. Lifetime used 76 on Windows and 75 on POSIX. Both single
and persistent failures ran at every one of those points. Peaks for
values, documents and boundaries were 1,322, 5,436 and 2,503 bytes.
Archive peaks were 68,718, 68,686 and 68,806 respectively in host order.
Tracking covers instrumented allocations. External provider internals
and process RSS are separate. ASan and UBSan covered POSIX probes.
LeakSanitizer was enabled on Linux only.

[Profile](../../../tests/fixtures/phase20/profile.meo) generated 32 identical
constant declarations per strategy. Builder, join and repeated concatenation
used 289, 191 and 186 allocations respectively. Builder checks the output
budget incrementally. This small case gives no evidence for a speed claim.
The one-handle 5,530-byte read required 27 allocations and 5,972 peak bytes.
Eleven independent 512-byte offset reads used 47 and 812. The latter can
observe a replaced path between reads. Prefer a snapshot for verified copies.
Clang filtering reduced allocations from 2,296, 2,367 and 22,782 to 753 per
host. The whole Mac AST exceeded the original 2,048 test ledger slots.
The profiler uses the larger compiler ledger. Runtime limits are unchanged.

[Publication](../../../tests/fixtures/phase20/publication.c) deliberately
shortens writes, then fails a write and reports a secondary close failure
after closing the real handle. A post-commit close error leaves a complete
new target. No-clobber collision leaves the old target. Each path closed
once and left no staging file. The release project verified two roots,
two distinct images, interruption before pointer replacement and restart.
The directory probe rejected hard links on all hosts and a symlink loop
on POSIX. These checks assume trusted writable parent directories.

Use the Unicode 17.0.0 data and license in
[std.text](../../../stdlib/text/native/unicode). The recipe pins five
canonical caseless keys independently of the Python Unicode version and
checks the database and two canvas steps from sample_data.py. Full Unicode
table parity across development Python versions remains a migration check.

The host fixture verified an empty argument, quotes, Unicode, separate
binary streams, missing executable, output overflow on each stream and
a timeout. A grandchild created a start marker and never reached its
delayed write. The native resource probe injected provider failure, a
collision, a missing parent and a nonempty directory. Cleanup preserved
the unrelated entry and a new acquisition succeeded. Windows also rejected
a junction loop. No stress or live networking tests ran.

| Host | Inspection build / run ms | Inspection image bytes | Release build / run ms | Release image bytes |
| --- | ---: | ---: | ---: | ---: |
| Windows | 971 / 1848 | 441344 | 849 / 1895 | 292352 |
| WSL | 825 / 717 | 381096 | 454 / 459 | 255616 |
| Mac | 187 / 346 | 352776 | 147 / 243 | 243304 |

The run column includes the project command. The inspection fixture locates
Clang relative to the selected driver, compares two differently constructed
trees, checks the generated fragment against `verify-constants --finals` and
builds an independent locked offline consumer. The values program's emitted C
excludes the TOML, digest, directory, child and filesystem implementation
symbols checked by the harness. The reference tool, sample consumers and
the Meo projects passed in sequence on each host. Both POSIX hosts ran
the allocation probes under sanitizers. Windows used allocation accounting.

## Host resource accounting

| Host | Clang | Installed bytes | Child peak bytes | Harness handles before / after | Inventory ms |
| --- | --- | ---: | ---: | --- | ---: |
| Windows | 23.1.5 | 316378561 | 6438912 | 133 / 133 | 26.27 |
| WSL | 21.1.8 | 330735780 | 23162880 | 5 / 5 | 4.70 |
| Mac | Apple 21.0.0 | 1635339879 | 2883584 | 5 / 5 | 3.56 |

The baseline observed the maximum child working set on Windows and the
child RSS high-water mark on POSIX. The latter can include launch overhead.
Handle counts are for the harness after warmup and after all commands.
The reference checks live tables, children and directories before reporting
its ledger. These are separate from Meo allocation counts and do not
measure every C++ allocation or transient native handle. Retained fixture
data was 5,538 bytes per host before temporary workspace cleanup. Installed
bytes include compiler, author executable, standard packages and toolchain
files. Logical sizes can count files reached through links more than once.

The inventory profile reads all 92 installed provider files' names in
reverse order, sorts them, verifies every lower bound and compares with
independent Python ordering. Each run used 3,287 allocations, peaked at
99,472 tracked bytes and ended at zero. Sorting has a fixed comparator.
There is no user callback to throw or mutate the input mid-comparison.

The [controlled replacement](../../../tests/fixtures/phase20/switch.c)
swaps a file after identity lookup and simulates denied access. The Meo
project checks original path and operation, rejects a portable name collision
and verifies retry without partial output. This is deterministic failure
injection. Paths still require a trusted parent under concurrent modification.
Installed Clang ran a separate preprocessing check with a Unicode filename,
spaces, a quoted definition, an empty argument and simultaneous output and
warning diagnostics.

## Final gate verification

The quick tier and 13 installed projects passed on Windows x64, WSL
Linux x64 and experimental macOS arm64. Both POSIX hosts passed the
instrumented ASan and UBSan probes. Linux additionally ran LeakSanitizer.
The tables above retain the original performance baseline. Allocation
counts for documents and boundaries include the final diagnostic changes.

### 20.7.5 Synchronous deadlines

The [deadline project](../../../tests/fixtures/phase20/deadline.meo) runs
a real child and checks its exit code. The [clock probe](../../../tests/fixtures/phase20/checkpoints.h)
injects expiry at the precise deadline. Expiry before launch starts no
process. Expiry immediately after a successful launch starts one process.
Each case drops the child owner exactly once and returns to zero tracked
bytes. An ordinary launch must then succeed. The host fixture separately
checks launch failure, overflow and descendant termination.

Capture checks elapsed monotonic time before and after launch, during
I/O, before each bounded wait and before returning. OS launch is
synchronous. An in-progress system call can return after the deadline.
A failed launch preserves its own diagnostic. A successful late launch
takes the timeout path with the child already under deterministic ownership.

### 20.10.4 TOML diagnostics

The [package generator](../../../scripts/sync_toml.py) checks each patch
location against the pinned source. The package parser records the byte
range of a recognized key in the original input. Recursive inline values
restore the outer key on success and retain the inner key on failure.
Only offsets cross the parser boundary. Meo copies the source spelling
before the document owner releases its storage. No change is made to the
driver parser, public compiler API or ownership rules.

The [documents project](../../../tests/fixtures/phase20/documents.meo)
checks the first error, quoted and dotted spelling, duplicate inline
keys and repeated tables. The [native probe](../../../tests/fixtures/phase20/toml_input.c)
checks the line of malformed UTF-8 and a successful retry. Invalid bytes
are tested at this boundary because Meo strings already require valid
UTF-8. Failures before a key is recognized have no key to report.
