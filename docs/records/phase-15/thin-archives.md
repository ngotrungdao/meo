# Phase 15.2D — Package-local thin archives

> **Historical record.** See the [package guide](../../language/native-packages.md#thin-archives-in-macos-packages)
> for the supported format and [platform matrix](../../architecture/platform-support.md#current-platform-matrix)
> for current host support.

## What the consumer built

The [project matrix](../../../tests/harness/native_archive_project_tests.py)
created a CLI consumer, a dependency with a two-member archive and a
library consumed from C. The experiment compared a BSD archive to a GNU
thin archive containing references to the same Mach-O objects. The live
function called a second archive, rendered four pixels offscreen and
checked Core Foundation. The unused object referenced an undefined
function. Loading every object would have broken the link.

The [reports](thin-archives.json) retain compiler, input and artifact
SHA-256 hashes, previous output hashes, rejection cases and observed
import providers. The ordinary archive, captured thin archive and repaired
thin archive each returned `12` in release, debug and library modes.
The test checked the chained bindings in every image.

| Import | Observed provider |
| --- | --- |
| `_CGContextFillRect` | CoreGraphics |
| `_CFStringGetTypeID` | CoreFoundation |
| `_simple_add` | `libadder.dylib` |

Each debug image matched its own dSYM UUID. Binary hashes can differ.
At the final link, a wrapper inspected the unlinked BSD archive descriptor
and found both definitions. It rejected thin descriptors and original
vendor paths. It then replaced just the live object with a same-size
object containing a different definition. That build used the captured
bytes. The next build rejected the stale index before launching the
linker. Repair restored the result and `meo run` output.

The test counted 35 rejected release builds, three debug builds and
three library builds. These included malformed indexes, invalid UTF-8,
out-of-range offsets, paths escaping the package, symlinks in either
position, hard links, a FIFO, a directory, duplicated identities, a
foreign CPU, nested archives, competing providers and missing objects.
Previously published files survived every rejection. With the selected
object absent and Clang unavailable, `check` and LSP diagnostics still
succeeded without changing the project. Standalone build and C emission
refused external members and preserved both earlier outputs.

## Review and compatibility

The [offline review test](../../../tests/harness/native_thin_review_tests.py)
pinned the selected target's archive and both objects. A malformed input
under another target remained unselected. Moving the tree produced the
same pin. Changing a single byte of the unused object left the archive
unchanged and caused `verify` and the reviewed `build` to reject the pin.
The test restored the inputs and verified the original inventory, lock
and published output. Review assumes a stable, trusted checkout between
verification and building. Ordinary lockfile behavior did not change.

The reader accepts a nonempty 32-bit GNU index with one UTF-8 name table.
Both original metadata and the private BSD representation must fit in
32 bits. The [format rules](../../language/native-packages.md#thin-archives-in-macos-packages)
exclude absolute and parent paths, nested or universal members, LLVM
bitcode and unindexed or 64-bit indexes. Authors must ship each referenced
object, including those a particular consumer leaves unused.

## Resource lifetimes

| Resource | Acquisition, use and release |
| --- | --- |
| Package path | The existing planner canonicalizes the path inside its owning package. The host borrows it for synchronous validation. |
| Archive and directory | The [host reader](../../../driver/host/macos/native_macos_libraries.c) reads the metadata and closes its descriptor. It opens the canonical directory without following symlinks and checks that the same archive still belongs to it. The directory closes on either outcome. |
| External objects | Each checked relative name is opened from the directory descriptor with `O_NOFOLLOW_ANY` and nonblocking reads. The host checks regular-file status, link count, size and identity, reads once, checks the file again and closes it. The device and inode list lasts only through this validation. |
| Parser and packer | The [reader](../../../driver/native/macho64/native_macho_archive.c) validates the table bounds and final packed size before capture. Each returned buffer transfers to its payload slot. Paths, index scratch, object bytes and partial output are released on any failed step. The completed BSD buffer replaces the original metadata in the existing snapshot. |
| Link and publication | Existing provider verification borrows the private snapshot. The [linker driver](../../../driver/host/macos/native_macos_link.c) stages inputs, rechecks their contents, reaps children and drops descriptors, watchers and stubs before publication. Snapshot teardown releases the packed bytes. Cleanup needs no fresh allocation. |

There are no new Meo values, callbacks, runtime tasks, exception paths
or retained native handles. The feature runs during the build. The tests
observe driver-owned resources and outputs. They cannot establish the
internal allocation behavior of vendor tools or macOS frameworks.

## Verification by host

The three groups ran serially. Each passed distribution verification,
the quick tier, created projects, delivery checks, ordinary archives,
offline review and portable parser checks. The ordinary controls returned
`10` in release, debug and C-client library modes and `12` after adding
a dynamic provider to the application.

| Host | Additional coverage |
| --- | --- |
| Windows x64 | Verified installed Windows compiler. LLVM `llvm-ar` 23.1.5 produced a second real arm64 Mach-O thin archive. Both readers accepted it. The native plan probe exercised 75 failed allocations. |
| WSL Linux x64 | Extracted distribution and bundled Clang with no PATH compiler. GNU `ar` 2.46 created an ELF thin archive for offline review. AddressSanitizer, UndefinedBehaviorSanitizer and leak detection covered the Mach-O reader and native plan with 96 failed allocations. |
| Experimental macOS arm64 | macOS 27.2.1, Apple Clang 21.0.0 and bundled SDK 27.2. Extracted compiler, native links in all three modes, framework imports and 96 native plan allocation failures. |

The [harness](../../../tests/harness/native_contract_probe.py) used Clang
to compile two real arm64 Mach-O objects. The [portable C probe](../../../tests/fixtures/native_thin_probe.c)
checked one capture per member, canonical private names and both definitions.
It rejected all 292 truncated prefixes, failed each callback after the
buffer transfer and successfully retried. Windows and Linux exercised
portable controls. Only the Mac linked thin Mach-O packages.

## Failure injection and recovery

The extended run exposed a missed SDK error. A failed `lstat` on a
readable `libSystem.tbd` alias could be hidden by a later successful
read. A [focused SDK fixture](../../../tests/fixtures/macos_system_projection_probe.c)
reproduced that behavior. The driver now propagates the I/O error with
the source and SDK path. Only `ENOENT` permits the versioned lookup.

The [ASan driver fixture](../../../tests/fixtures/macos_driver_allocation_probe.c)
tracks allocations and checks descriptor state, signal restoration and
staging directories. The [created application and library test](../../../tests/harness/run_macos_package_tests.py)
failed each observed allocation and I/O step individually. The I/O cases
include member and directory opens, reads, identity checks, delayed close
errors, staging writes, descriptor readback and filesystem event checks.

| Product | Allocation failures | I/O failures | Live tracked allocations | Leaked descriptors |
| --- | ---: | ---: | ---: | ---: |
| Application | 85 | 211 | 0 | 0 |
| Exported library | 93 | 217 | 0 | 0 |

All 606 injected failures preserved prior products. Both targets also
rejected missing and corrupt unused members under instrumentation, stopped
during a partial framework write and reaped an interrupted linker. The
test checked subsequent successful builds, output, exports and restored
signal masks. The SDK probe passed with ASan and UBSan on the Mac and WSL,
including 13 malformed stubs, an alias lookup error and five allocation
failures. The rebuilt Mac distribution also passed the framework project
with AppKit reexports and a nested Accelerate provider. No stress, live TCP or
interactive GUI tests were run.

## Reproduction

Use the [installation guide](../../guides/installation.md) and an existing
report directory. Supply absolute paths for `<meo>` and `<clang>`.

```text
python -B tests/harness/native_thin_review_tests.py --compiler <meo>
python -B tests/harness/native_archive_project_tests.py --compiler <meo> --report <out>/ordinary.json
python -B tests/harness/native_contract_probe.py --cc <clang> --thin
```

Append `--gnu-ar /usr/bin/ar` to the first command on Linux. Add
`--sanitize` on Linux or `--llvm-ar <llvm-ar>` where available to the
third. On the Mac, clear `MEO_CLANG` and `SDKROOT` and run the following
additional checks.

```text
python3 -B tests/harness/native_archive_project_tests.py --compiler <meo> --thin --report <out>/thin.json
python3 -B tests/harness/run_macos_native_headers_tests.py --archive-only --compiler <meo> --cc /usr/bin/clang --reference-cc /usr/bin/clang
python3 -B tests/harness/run_macos_package_tests.py --thin-archive-only --compiler <meo> --cc /usr/bin/clang --reference-cc /usr/bin/clang
```
