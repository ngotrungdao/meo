# Phase 15.1 — Native package baseline

> **Historical record.** Current setup is in the [installation guide](../../guides/installation.md).
> The [language specification](../../language/specification.md) governs behavior.
> These measurements describe the compiler before the [15.2 link work](../../roadmap.md#152--link-libraries-used-by-c-units).

## Reproduction

Run from the repository root with an extracted Meo installation and an
existing empty output directory. Substitute its executable for `<meo>` and
the directory for `<out>`. Use Python 3 with the prerequisites for
[offline author review](../../language/native-packages.md#offline-package-review-and-delivery).
Run each command separately, on one host at a time.

```text
python -B tests/harness/native_project_tests.py --compiler <meo> --adapter-baseline --report <out>/link.json
python -B tests/harness/native_system_libraries.py --compiler <meo> --report <out>/sqlite.json
```

The first command needs no vendor inputs. It creates three fresh
`meo create cli addapp` projects with a sibling `adder` dependency. The
second uses the OS SQLite runtime and also checks system zlib on macOS.
Neither command needs GUI headers, a desktop session or network access.

For the separate header check, obtain [Nuklear v4.13.4](https://raw.githubusercontent.com/Immediate-Mode-UI/Nuklear/v4.13.4/nuklear.h)
and the [LVGL v9.6.1 archive](https://codeload.github.com/lvgl/lvgl/tar.gz/refs/tags/v9.6.1).
Place the downloads outside the installation. The harness never downloads
or executes either library.

```text
python -B tests/harness/native_discovery_inputs.py --nuklear <path>/nuklear.h --lvgl <path>/lvgl.tar.gz --output dist/phase15.1/inputs
python -B tests/harness/native_discovery_tests.py --compiler <meo> --inputs dist/phase15.1/inputs --report <out>/headers.json
```

The [original Windows record](windows-discovery.json) pins the two download
hashes, header paths, definitions and 31 signatures. Staging keeps the
Nuklear header and 809 LVGL headers or include fragments at the archive
root or below `include` and `src`. Each host verifies the same sorted
SHA-256 list of relative paths and contents before scanning. A mismatched
tree fails the check. Only the [inventory](../../../tests/test_inventory.json)
invocation permits a skip when the entire input directory is absent.
No upstream source goes into a Meo release.

For the independent cleanup checks, use a fresh `<scratch>` path per run.
Use the bundled Clang and the install directory for `<cc>` and `<install>`
on Windows. On Linux and macOS use `/usr/bin/clang` and omit
`--llvm-root <install>`. Append `--sanitize` to the last two commands
on Linux.

```text
python -B tests/harness/native_lifetime_tests.py --compiler <meo>
python -B tests/harness/native_contract_probe.py --cc <cc>
python -B tests/harness/native_analysis_probe.py --save <scratch> --llvm-root <install>
```

## Header evidence

| Meo 0.1.0 target | Clang | Recorded inputs, Nuklear / LVGL | Host reports |
| --- | --- | ---: | --- |
| Windows x64 | 23.1.8 | 13 / 244 | [Headers](windows-headers.json) · [Link](windows-link.json) · [SQLite](windows-sqlite.json) |
| WSL Linux x64 | 21.1.8 | 20 / 251 | [Headers](linux-headers.json) · [Link](linux-link.json) · [SQLite](linux-sqlite.json) |
| Experimental macOS arm64 | Apple 21.0.0 | 25 / 270 | [Headers](macos-headers.json) · [Link](macos-link.json) · [SQLite](macos-sqlite.json) |

The header reports include the target triple, Meo and Clang hashes,
review script hash, provider version, definitions and a digest over the
dependency names and hashes. Input counts include each test manifest and
target-specific system headers. Those differed across installations.
All 14 Nuklear and 17 LVGL original signatures matched exactly, as did
the 6 and 10 additional workflow signatures across the three hosts.

| Public header | Distinct prefixed names | Literal `*` in signature | With `FullComment` | Current candidates | Scalar filter across includes | Also omit comments |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Nuklear v4.13.4 | 518 | 482 | 99 | 0 | 0 | 0 |
| LVGL v9.6.1 | 1,979 | 1,856 | 1,927 | 0 | 3 | 61 |

The [fixture](../../../tests/harness/native_discovery_tests.py) counts
top-level Clang function declarations by spelling, keeping the last
declaration. A literal asterisk misses pointers behind typedefs.
The last two columns are diagnostic experiments. The unchanged
[inspector](../../../scripts/native_review.py) produced zero declaration
bytes for each entry header. The experiments neither generate bindings
nor establish safe ownership.

## What the link cases isolate

The dependency exposes `bridge_sum` through `bridge.h`. Its independent
`bridge.c` includes `add.h` and returns `simple_add(a,b)`. The manifest
lists that last symbol under `linked_symbols`. The fixture builds a
one-symbol indexed COFF or ELF archive, or a Mach-O dylib on macOS.
Each rejection starts with a working published executable. The harness
compares all published file hashes before and after both rejected commands
and snapshots the project across `check` and LSP diagnostics.

| Meo use of `simple_add` | Check and LSP | Build and run | Inputs observed |
| --- | --- | --- | --- |
| No declaration | Missing extern at `src/addapp/main.meo` line 3, LSP range 2:7–2:12, zero-based | Both reject before linking | None |
| Declared, only C calls it | Clean | Both fail to resolve `simple_add` | `bridge.h`, `bridge.c` |
| Called directly as well | Clean | Both succeed, run prints `9` | Both bridge files, `add.h` and provider |

The first rejection follows the [mixed provider rule](../../language/native-packages.md#r1-mixed-native-providers).
The second exposes the selection defect. For the successful control,
the driver prints the selection only on failure. After measuring the run,
the test introduces a temporary `#error` in the same unit, checks the
selection trace and rollback, then restores the unit. The direct call is
only a control. No package should need it to force linking.

## Frozen workflows

The [operation lists](workflows.json) assign each requested function to
package code, backend work, measurement or comparison. The following
scenarios define the comparison for later generation. No GUI code ran in
15.1. All GUI pointers, callback data and storage belong to native owners.
Release partial acquisitions in reverse dependency order. A failure,
cancelled turn or full queue must never prevent required cleanup.

### Nuklear

Use a fixed context, three fixed conversion buffers and a 16-byte edit
buffer with an explicit byte count. Keep the backing blocks, font, glyph
data and draw configuration valid through their last use. Use the default
allocator entry only for discovery comparison. The selected flags do
not enable the built-in font baker. Account separately for backend font
data, width and glyph callbacks, the native filter, window input translation,
texture upload and rendering.

1. Bracket each input snapshot with begin and end. Drive a press and
   release on the button. Increment the Meo counter exactly once from 0 to 1.
2. Focus the edit widget and enter `aé`. Verify the three UTF-8 bytes
   `61 c3 a9` and the returned length before exposing text. Reject an invalid
   length or split code point. Pair each window begin with end even when
   collapsed. Skip widgets in the collapsed case.
3. Convert a visible frame, check status, and consume nonempty commands
   before clearing the buffers and context. Draw another frame after an
   early exit. Free descriptors and context before releasing caller-owned
   blocks and font storage. The renderer owns its device resources.

### LVGL

Use one entry-thread session and a 320 by 240 software display. The
backend supplies stable pixel storage, synchronous flush completion after
the last read, pointer snapshots and bounded ticks. Keep the display,
its original screen and the input device alive across both generations.

1. Create and load a screen with a centered 96 by 48 button and a child
   label. Copy `0` into the label. Keep the retaining setter as a review
   comparison only. It cannot accept an ordinary temporary string.
2. Click at (160, 120). Copy the event code and validated token into a
   bounded queue. After the native call, drain the event once, update the
   label to `1` and verify a flushed frame. Retain no borrowed event pointer.
3. Remove the click handler while its descriptor is valid. Switch back to
   the original screen before deleting the parent. Keep deletion tracking
   active through recursive invalidation. Reject old tokens and queued events
   even after recreation. Never free children individually after parent
   deletion. Stop input and outstanding flush work, delete the input device
   and display, release backing storage, then deinitialize the session.

### SQLite

Open `:memory:`, prepare `SELECT 6*7`, check one row, read column zero
as 42, require completion, and finalize exactly once. A failed prepare
of `SELECT FROM` must leave no statement. Close the database and check
shutdown. This control uses a test-only dynamic adapter to reach all three
system providers. The [direct declarations](../../../tests/harness/native_real_packages.py)
remain the reference for generating the six package calls in 15.5.

In a separate process, bind two three-byte payloads containing a NUL,
overwrite the inputs, and check text, blob, null and empty results.
Fail each scratch allocation before copying successfully. Never reuse
borrowed column data after conversion, step or reset. Check busy close,
an error returned by finalization and a successful close after both
statements are consumed. Unload the provider after shutdown in both cases.

## Cost and cleanup

Count review effort in distinct functions to examine. Human review time
was not logged. A symbol count says nothing about the complexity of a
callback or the safety of a binding.

| Workflow | Package functions | Other review work | Handwritten C and headers |
| --- | ---: | --- | --- |
| Nuklear | 18 | 1 native filter, 1 comparison | Unavailable until 15.8 |
| LVGL | 15 | 11 display, input and pump calls, 1 comparison | Unavailable until 15.9 |
| SQLite | 6 | 4 measurement calls, 9 extra copy and lifetime calls, 1 additional macOS accounting call | 191 test adapter lines plus 1 prototype |
| Link control | 2 | One adapter entry and one provider symbol | 3 bridge lines plus 3 provider lines |

The C counts include every physical line, including platform branches,
comments, instrumentation and negative controls. The [SQLite adapter](../../../tests/fixtures/native_sqlite_lifetime.c)
total includes both scenarios and the OS loader. It cannot estimate the
size of a scalar binding alone. Application authors wrote zero C in both
created projects. Neither uses generated binding code. GUI package glue,
renderer code, application C output, build times, copies, peak memory and
teardown remain unmeasured because the GUI tests only inspect headers.

Each row below records one clean release `meo build` after analysis.
It excludes preparation of the test provider, `meo run` and debug builds.
`MEO_TRACE_NATIVE_BYTES=1` measures the staged application C before the
driver removes it. Independent C units and the executable are counted
separately. Timings are observations, unsuitable for regression thresholds.
Successful rebuilds can produce different hashes. Compare the pre-existing
artifact against each failed publication within the same case.

| Host | Project | Build ms | Application C bytes | Executable bytes |
| --- | --- | ---: | ---: | ---: |
| Windows | Link control | 3,194.41 | 234,017 | 89,600 |
| Windows | SQLite | 2,250.49 | 233,454 | 96,256 |
| WSL Linux | Link control | 499.58 | 233,209 | 46,512 |
| WSL Linux | SQLite | 929.59 | 232,646 | 50,360 |
| macOS | Link control | 161.57 | 233,753 | 73,104 |
| macOS | SQLite | 88.73 | 233,190 | 73,496 |

| Host | System SQLite | Scalar peak bytes | Copy peak bytes | Live SQLite bytes after each shutdown | Native planning failures injected |
| --- | --- | ---: | ---: | ---: | ---: |
| Windows | 3.53.4 | 70,160 | 70,520 | 0 | 72 |
| WSL Linux | 3.46.1 | 64,056 | 65,456 | 0 | 93 |
| macOS | 3.54.0 | 155,864 | 156,232 | 0 | 93 |

The initial macOS run returned zero even for peak usage. A standalone
open showed that the SDK's `SQLITE_CONFIG_MEMSTATUS` switch produced
observable allocations. Only the dedicated macOS measurement processes
enable it before opening SQLite. Windows and Linux use the provider
default. The [harness](../../../tests/harness/native_system_libraries.py)
marks both byte readings unavailable if the high-water mark stays zero.

On each host the scalar and copy runs each acquired and closed one database.
They finalized one and two statements respectively. The scalar query and
link control copied no payload buffers. The copy case used two transient
binds totaling six bytes and four explicit adapter copies totaling twelve
bytes. Both temporary buffers were freed. The figures exclude unobservable
internal copies, vendor allocations outside SQLite accounting and process
RSS. The integer-only link bridge has no heap resources to release.

All three hosts passed the quick tier, extracted installation verification,
native lifetime suite and independent planning and analysis probes.
The planning checks ended with no staged files or live tracked allocations.
The analysis ledger peaked at 45,740 bytes and ended at zero on each host.
Linux also ran AddressSanitizer, UndefinedBehaviorSanitizer and leak detection
on those probes and a standalone C caller of both SQLite modes. No stress,
live TCP or 10.10 tests ran.
