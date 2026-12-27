# Phase 15.2E.1A through 15.2E.1F — Portable native archives

> **Historical record.** See the [native package guide](../../language/native-packages.md#portable-archive-inputs)
> and [platform matrix](../../architecture/platform-support.md#current-platform-matrix)
> for current support. The [host reports](archive-expansion.json) retain the
> measurements, hashes, receipts and rejected cases from these runs.

## 15.2E.1A — Reader and baseline

The original [COFF and ELF reader](../../../driver/native/archive/native_archive.c)
handled conventional indexes, including the two COFF maps. The
[Mach-O reader](../../../driver/native/macho64/native_macho_archive.c)
used BSD indexes and a separate implementation to repack package-local
thin archives on macOS. The [author inventory](../../../scripts/native_review.py)
had another thin parser. Compare the earlier [Mac thin results](thin-archives.md)
and [bitcode results](bitcode.md).

The new [header reader](../../../driver/native/archive/archive_view.h)
checks ranges, padding, file names and numeric fields. The private
[plan](../../../driver/native/archive/archive_plan.h) borrows the captured
root. It owns a stack of index tables, external paths and buffers. Embedded
members borrow checked ranges from a parent. A frame releases its claims on
pop. The outer cleanup releases any still active frames, captures and plan
after verification, including on the first failed acquisition. No graph or
symbol pointer survives the invocation.

The [project comparison](../../../tests/harness/native_archive_expansion_tests.py)
used the previous compiler and the updated one with the same fixture source
and corresponding host toolchain. Each row reports a single `meo run` with
a build and launch. The control returned `10` in every case.

| Host | Earlier ordinary ms | Current ordinary ms | Thin ms | Earlier / current / thin peak bytes | Earlier / current / thin sampled temporary bytes |
| --- | ---: | ---: | ---: | --- | --- |
| Windows x64 | 2460.16 | 2435.69 | 2470.54 | 11,796,480 / 11,833,344 / 11,890,688 | 917,055 / 916,571 / 917,053 |
| WSL Linux x64 | 588.18 | 466.61 | 466.77 | 104,386,560 / 104,378,368 / 104,460,288 | 284,368 / 284,368 / 284,368 |
| Experimental macOS arm64 | 294.80 | 294.08 | 293.27 | 40,730,624 / 40,779,776 / 40,779,776 | 233,768 / 233,768 / 233,768 |

Windows measured the driver peak working set. POSIX used `wait4` resource
usage, which may include waited-for children. Named temporary files were
sampled every 20 ms. Anonymous storage and files shorter lived than the
sample period can be missed. These observations do not establish a speed
change. Archive timestamps, build paths and debug identifiers can change
binary hashes across builds. Rollback checks compare a given publication
with its own saved hashes, including headers, symbols and debug files.

## 15.2E.1B — Thin archives

The common planner selects the existing package libraries. For a standalone
`--native-lib`, the explicit file's canonical parent supplies the directory.
The same rule applies to `--emit-c`. No manifest or command grammar changed.

- [Windows](../../../driver/host/windows/archive_capture.h) checks reparse
  attributes, final path, file ID, link count and size with a handle that
  excludes writes. It releases each member handle after capture and unmaps
  the source and private file views before closing their owners.
- [Linux and macOS](../../../driver/host/posix/archive_capture.h) pin the
  parent directory, open each component relative to it without following
  links, compare identity and metadata before and after reading and close
  the prior directory on descent. The private stream closes after mapping.
  The consuming host releases its read-only mapping after staging.
- The target implementation still checks the objects, selected symbols,
  relocations and final providers. The linker receives an ordinary private
  archive. No external object path is passed through. The existing Windows
  witness, Linux descriptor and Mac descriptor checks stay in place.

On each host the selected `archive_add` called `archive_step` in a second
archive. The next object, `unused`, would have introduced an unresolved
`orphan` import. The [ordinary and mixed matrix](../../../tests/harness/native_archive_project_tests.py)
also called `simple_add` in a shared library and returned `12` in both
release and debug. Missing, malformed, foreign, missing-definition and
duplicate providers failed in release, debug and exported-library builds.
The expanded project covered paths containing spaces and Unicode, a changed
working directory, standalone C output, a relocated consumer, missing files,
hard links and traversal. POSIX also exercised symlinks. Mac tested live
replacement after capture, a stale index and repair with SDK frameworks.

## 15.2E.1C — Nested archives

The driver walks depth first in physical member order. An embedded regular
archive contributes its leaves at that position. A GNU `/offset:header`
reference contributes the selected inner member only. Distinct offsets may
share one external archive capture. Selecting the same leaf twice, a cycle,
an embedded thin archive, an ambiguous provider or a parent index that
cannot account for the selected definitions fails before publication.
Diagnostics identify the archive, nested positions and external names when
available. The [offline reader](../../../scripts/archive_input.py) records
ordered references and hashes. The [pin tests](../../../tests/harness/native_thin_review_tests.py)
relocated the tree and changed a dependency without editing its parent.

All three hosts returned `10` for the flat, embedded and external-offset
controls. Linux also consumed GNU `ar rcsT` output referencing members of a
regular archive. The driver and author tests rejected wrong offsets, stale
metadata and dependency drift. A 16-level input succeeded, deeper input
failed and an immediate retry succeeded. Small fixtures seed the visit,
symbol and capture counters at the boundary to test one extra unit without
creating a large workload.

## 15.2E.1D — Index widths and resource bounds

| Source | Read | Private output | Native link |
| --- | --- | --- | --- |
| Conventional target archive | Existing COFF, ELF or Mach-O reader | Existing target path | All three native controls |
| GNU `/` thin and indexed nested | Big-endian 32-bit index | GNU 32 on Windows and Linux, BSD 32 on Mac | All three |
| GNU `/SYM64/` | Big-endian 64-bit count and offsets | Checked conversion to target index | All three, independent small fixture |
| BSD `__.SYMDEF_64` | Little-endian 64-bit sizes and pairs | Checked conversion to target index | All three, also Apple `libtool -toc64` on Mac |

The producer's object, relocation and ABI widths remain unchanged. The
writer verifies that each leaf and its index fit, emits chunks of at most
64 KiB, compares the mapped index and object ranges and invokes the
target verifier before linking. Provider marking still uses the normal
host index limits. Wide input support does not imply wide output support.

An expanded library allows 16 levels, 4,096 member visits, 8,192 symbol
claims, 64 MiB total capture and a separate 64 MiB normalized image.
The reader keeps captured inputs until validation and borrows embedded
slices. The mapped image and any later target-specific staging are separate
from the capture budget. External reads are serial. A parent, current
directory and successor suffice for POSIX traversal. Author review hashes
ordinary inputs incrementally and hashes captured external bytes once.
The author tool also builds Python objects and output files.

The [offset and failure probe](../../../tests/fixtures/native_archive_probe.c)
read 144 bytes in five operations from a simulated 4,294,967,366-byte
input. It failed each read independently, checked extents around 2³²
and rejected arithmetic overflow. The simulation wrote no large file.
The separate small repack wrote 1,238 bytes. Tracked plan allocations
peaked at 264,933 bytes for two leaves and 267,063 bytes at depth 16.
These totals exclude the test buffers, OS mappings, stack and backend.
The project rejected bogus index entries at 2³² − 1, 2³², 2³² + 1 and
2⁶⁴ − 1 on every host. Real multi-gigabyte files remain unverified.

## 15.2E.1E — Offline preparation

The [author tool](../../../scripts/prepare_bitcode.py) compared the
producer, LLVM identifier, triple, layout, function attributes and scalar
signatures with the installed compiler's reference profile. See each
report's `mixed.receipt.tool` and `options` for file hashes and exact
flags. The input named `inner.a` supplied a reviewed native `plus` and
bitcode `simple_add` and `sample`. The first object kept its input hash.
Only the two bitcode modules were compiled. `simple_add` imported `plus`
and no external runtime dependency was needed. The author must verify
native signatures before opting into `--reviewed-native`.

| Host and installed producer | Target | Single / pair conversion ms | Single / pair total preparation ms | Native / prepared C link ms |
| --- | --- | ---: | ---: | ---: |
| Windows, Clang 23.1.5 | `x86_64-w64-windows-gnu` | 83.216 / 200.550 | 632.189 / 891.310 | 98.688 / 85.865 |
| WSL, Ubuntu Clang 21.1.8 | `x86_64-unknown-linux-gnu` | 32.133 / 64.356 | 418.230 / 478.155 | 37.297 / 35.573 |
| Mac, Apple Clang 21.0.0 | `arm64-apple-macosx11.0.0` | 11.910 / 23.897 | 147.184 / 172.134 | 23.885 / 29.589 |

The [relocated projects](../../../tests/harness/native_bitcode_project_tests.py)
used a single module and a pair for the conversion measurements. Release,
debug and an independent C client all produced `42` and three true checks,
including separate rounding and negative zero. Checked overflow raised
the same error in both application modes. The client observed `MEO_FATAL`
then `MEO_FAILED`, kept the prior output and destroyed its context.
Library exports and headers matched their native controls. Invalid inputs
preserved the installed products through rejection and repair.

The [mixed archive test](../../../tests/harness/native_bitcode_archive_tests.py)
timed the compiler driver's link command with the same precompiled C caller
and either the ordinary or the prepared archive. Both programs passed.
The Meo consumer returned `9` after removing the source archives. Times
are individual samples. The higher Mac link time in this sample warrants
a repeated comparison before drawing a performance conclusion.

## 15.2E.1F — Delivery and cleanup

All three isolated installations passed the quick tier, architecture
policy, distribution manifest, bundled compiler without a PATH Clang,
ordinary and expanded archive projects, pinning, offline preparation and
native consumer comparisons. Each consumer started with `meo create cli`.
The expanded case removed a referenced object and pointed `MEO_CLANG`
at a missing compiler for `check` and LSP. Analysis left the project
unchanged. The package lock, single Windows guard and existing publication
path remained in use. Test groups ran sequentially.

| Check | Windows x64 | WSL Linux x64 | Experimental macOS arm64 |
| --- | ---: | ---: | ---: |
| Expanded project rejections followed by repair | 12 | 13 | 13 |
| Original author rejection cases | 17 | 17 | 17 |
| Native package allocation failures | 75 | 96 | 96 |
| Host capture faults with immediate retry | 29 | 28 | 28 |
| Mixed preparation allocation failures | 26 | 26 | 30 |
| Mixed short writes / failed compiler / interruption | 4 / 1 / 1 | 4 / 1 / 1 | 4 / 1 / 1 |
| Mixed tracked children reaped / streams closed | 17 / 211 | 17 / 215 | 17 / 219 |
| Final tracked host buffers / handles / mappings | 0 / 0 / 0 | 0 / 0 / 0 | 0 / 0 / 0 |
| Author handle delta / retained invocations | 0 / 0 | 0 / 0 | 0 / 0 |

- The [host probe](../../../tests/fixtures/native_archive_capture_probe.c)
  instruments the actual file, allocation and mapping calls. It uses a
  stand-in object verifier so failures can be isolated. Each injected
  close error follows a real release. Every failed attempt is followed by
  another successful capture in the same process. The project matrix uses
  the real object verifiers.
- Each host checked 292 truncated metadata prefixes. The plan probe
  failed all eight tracked allocations in the short case and 23 at the
  depth limit. Each also exercised two interrupted reads, a rejected
  image, five partial writes including disk-full and interrupted writes
  and two failed readbacks. Teardown needed no new allocation. The probe
  counted zero live tracked bytes and the project checked staging cleanup.
  Linux ran the probes with ASan, UBSan and leak detection.
- The [author failure harness](../../../tests/harness/native_bitcode_faults.py)
  owns captured bytes, child streams and the temporary publication
  directory per invocation. On exception or interruption it terminates
  and waits for a running child, closes the streams and removes partial
  output. Only a verified archive, matching header and receipt in a fresh
  version directory are published. The original single-target harness
  additionally injected 27 allocation failures per host and reaped 17
  children each. No registration, background worker or outstanding
  asynchronous operation belongs to the archive reader.
- The Mac SDK and thin matrix preserved products on 35 release, three
  debug and three library rejections. The instrumented Mac driver with
  ASan recovered from 84 allocation and 216 I/O failures in the application
  and 92 allocation and 222 I/O failures in the library. Both survived
  interrupted staging and link cancellation, restored signal handlers,
  reaped children and ended with no leaked descriptors or tracked
  allocations. Carry these cases into the Mac release review.

**Failures and exclusions.** The older Windows install failed an editor
fixture during setup. A fresh build passed. The first Mac quick checkout
omitted editor assets. The complete checkout passed. No final targeted
suite failed. Counts cover the instrumented ownership boundaries only.
Python, toolchain and OS internals were not exhaustively instrumented.
No stress, live TCP, interactive GUI or multi-gigabyte tests ran. The Mac
remains experimental. Direct bitcode linking, ThinLTO and whole-program
LTO remain outside this profile. Some producers emit indistinguishable
[unmarked full-LTO inputs](bitcode.md#producer-and-optimization-limits).

### Reproduce

Follow the [installation guide](../../guides/installation.md) to prepare
an isolated native installation on each host. Use its compiler and bundled
Clang, an existing report directory, and a clean environment without
`MEO_CLANG` or `SDKROOT` overrides. Use host Clang for the C probes on
POSIX. Run one host at a time.

```text
python -B tests/harness/run_quick.py --compiler <meo> --cc <bundled-clang>
python -B tests/harness/check_architecture.py
python -B scripts/distribution.py --verify <install> --source-root .
python -B tests/harness/check_bundled_toolchain.py --compiler <meo>
python -B tests/harness/native_archive_project_tests.py --compiler <meo> --report <out>/ordinary.json
python -B tests/harness/native_archive_expansion_tests.py --compiler <meo> --report <out>/expanded.json
python -B tests/harness/native_thin_review_tests.py --compiler <meo>
python -B tests/harness/native_contract_probe.py --cc <probe-clang> --thin
python -B tests/harness/native_bitcode_tests.py --compiler <meo> --report <out>/bitcode.json
python -B tests/harness/native_bitcode_archive_tests.py --compiler <meo> --report <out>/mixed.json
python -B tests/harness/native_bitcode_project_tests.py --compiler <meo> --report <out>/prepared.json
```

For the earlier control pass `--baseline` to the expansion test with the
earlier compiler beside the same tools and a separate report. Windows used
`--llvm-ar <llvm-ar>` on the contract probe. Linux used `--sanitize` on
that probe, `--sanitize-cc /usr/bin/clang` on the bitcode test and
`--gnu-ar /usr/bin/ar` on the pin test. On macOS also run the following.

```text
python3 -B tests/harness/native_archive_project_tests.py --thin --compiler <meo> --report <out>/thin.json
python3 -B tests/harness/run_macos_package_tests.py --thin-archive-only --compiler <meo> --cc /usr/bin/clang --reference-cc /usr/bin/clang
```

### Roll back

Retain the last verified package directory and receipt. Restore that
version's manifest, matching native archive and header together. For a
thin package restore its complete relative member tree. Check the old
review pin and rebuild offline before retiring the failed version. To
support an older driver, publish a conventional self-contained archive of
native objects with a target-native index. Restore the matching compiler,
runtime and standard library as a unit if rolling back the installation.
