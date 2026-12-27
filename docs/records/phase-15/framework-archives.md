# Phase 15.2B — macOS SDK frameworks with static archives

> **Historical record.** See the [package guide](../../language/native-packages.md#combining-archives-and-sdk-frameworks)
> for current requirements and the [installation guide](../../guides/installation.md)
> for toolchain setup.

## Installed project results

The [consumer test](../../../tests/harness/native_framework_project_tests.py)
uses `meo create cli`, `meo build`, `meo run` and an independent C client
of an exported library. One dependency supplies an indexed archive. A
second supplies a C unit and the framework settings. All three hosts
verified 64 bytes of a four-by-four RGBA surface. Four red pixels plus
one successful initialization give `5`. A vendor shared library adds
two to give `7`. The [project reports](framework-archives.json) include
compiler, archive and output hashes.

| Host | Renderer | Release / debug / C client | With shared provider |
| --- | --- | --- | --- |
| Windows x64 | Software | 5 / 5 / 5 | 7 / 7 / untested |
| WSL Linux x64 | Software | 5 / 5 / 5 | 7 / 7 / untested |
| Experimental macOS arm64 | CoreGraphics | 5 / 5 / 5 | 7 / 7 / 7 |

Each host passed distribution verification and the quick tier in
sequence. Windows used the installed 15.2 compiler for this Mac driver
change. Linux and Mac used freshly extracted toolchains and passed a
project smoke test with Clang absent from PATH. Both also passed the
[archive cases](../../../tests/harness/native_archive_project_tests.py)
and [adapter cases](../../../tests/harness/native_project_tests.py).
The Mac ran macOS 27.2.1 with Apple Clang 21.0.0 and SDK 27.2. The
[standalone path](../../../tests/harness/run_macos_native_headers_tests.py)
also verified a universal archive, rejection of a foreign CPU and a C
provider with the same name as a system function.

The Mac test requested CoreGraphics, CoreFoundation, AppKit and Metal.
It drew through CoreGraphics and called `CFStringGetTypeID` from the
other package. A second release run requested only AppKit and returned
`7` using the reexported APIs. No window, GPU or live input was required.
A missing framework failed all three Mac build modes, preserving the
previous artifacts and staging area. Restoring the manifest repaired
each build. Windows and Linux ignored Mac-only settings. On every host
`check` and LSP succeeded in an isolated installation without Clang and
left the project unchanged even with the missing framework selected.

## Ownership and verification

1. The [SDK reader](../../../driver/host/macos/native_macos_system.h)
   resolves SDK aliases inside the selected SDK and reads a regular
   file once. On Darwin the all-components no-follow mode replaces the
   final-component mode because combining them caused an invalid open.
   The reader closes the descriptor on success and on failure.
2. The [framework reader](../../../driver/host/macos/native_macos_framework.h)
   owns one buffer and pointer table per file. Documents borrow names,
   versions, edge lists and symbol lists until projection. An iterative
   walk follows declared reexports. A private child can be resolved only
   inside its own umbrella. A separate public request must match the
   resolved file. An explicit arm64 slice takes precedence over arm64e.
3. Each requested framework receives a fresh self-contained stub and
   sorted index of strong C exports. The build's [snapshot set](../../../driver/host/macos/native_macos_libraries.c)
   owns the copies. The graph releases documents, pointer tables and
   buffers even if only some roots succeeded. The build releases every
   partial or completed projection when its snapshot set expires.
4. The [linker](../../../driver/host/macos/native_macos_link.c) passes
   read descriptors for the generated stubs alongside checked objects,
   archives and the compiler runtime. It checks bytes, metadata and
   modification events after linking. Debug symbols are generated before
   closing descriptors. It removes named temporary stubs on every exit.
   The [image verifier](../../../driver/host/macos/native_macos_image.c)
   checks install names, SDK versions, dependency ordinals and bound
   symbols against the retained export indexes and vendor declarations.
   Unrequested dependencies and mismatched imports block publication.
5. The widget borrows its caller's 64-byte stack buffer for a synchronous
   draw. It releases the bitmap context before the color space. Early
   returns after the first and second acquisitions and a complete draw
   account for three color spaces and two contexts per call. Counts
   must balance after each return. No callback, task, worker or resource
   crosses the call. No Meo ownership, exception, runtime or ABI rule
   changed.

## Failure accounting

The [instrumented builds](../../../tests/harness/run_macos_package_tests.py)
used AddressSanitizer, allocation tracking, descriptor checks and
comparisons of the previously published output. Every injected failure
preserved the product, left zero tracked allocations and restored the
descriptor set. A clean rebuild followed each sweep.

| Path with CoreGraphics | Allocation failures | I/O failures |
| --- | ---: | ---: |
| Application | 74 | 34 |
| Exported library | 82 | 42 |

A separate archive-only regression repeated the same failure checks
without frameworks. It passed 65 allocation and 31 I/O failures for
the application, and 73 allocation and 39 I/O failures for the library.
These counts are separate from the framework totals.

Both products with CoreGraphics rejected a competing definition, an identical-byte rewrite
of a staged framework, an unexpected framework-shaped dependency and
a CoreGraphics import redirected to libSystem. Both reaped an interrupted
linker child. Replacing the original archive during the application link
left the captured result unchanged.

The [framework probe](../../../tests/fixtures/macos_framework_projection_probe.c)
exercised public aliases, versioned files, embedded and separate stubs,
a shared dependency reached by two paths and distinct arm64 and arm64e
exports. On Linux and Mac it rejected nine malformed or escaping cases
and passed 25 allocation failures. The Mac [libSystem probe](../../../tests/fixtures/macos_system_projection_probe.c)
rejected 13 malformed inputs and passed five allocation failures. Both
used AddressSanitizer and UndefinedBehaviorSanitizer and finished with
zero live tracked allocations. The native planning probe passed 96
failures on each POSIX host, with leak detection enabled on Linux.

## Scope

One real Mac SDK and synthetic layouts were tested. Thin archives,
bitcode, unsupported TAPI layouts and direct Objective-C or Swift
bindings remain outside this path. The tests account for resources
acquired by the fixture and driver. They cannot observe all allocations
inside Apple tools or a third-party library, or guarantee which dylib
a machine loads later. No LVGL, Nuklear, interactive desktop, iOS,
live TCP or stress test ran.

## Reproduction

After the quick tier, use an extracted distribution on each host.

```text
python -B tests/harness/native_framework_project_tests.py --compiler <meo> --report <out>/frameworks.json
```

On macOS, use the same extracted compiler for the additional checks.

```sh
python3 -B tests/harness/run_macos_native_headers_tests.py --archive-only --compiler "$MEO" --cc /usr/bin/clang --reference-cc /usr/bin/clang
python3 -B tests/harness/run_macos_package_tests.py --framework-archive-only --compiler "$MEO" --cc /usr/bin/clang --reference-cc /usr/bin/clang
python3 -B tests/harness/run_macos_package_tests.py --archive-only --compiler "$MEO" --cc /usr/bin/clang --reference-cc /usr/bin/clang
```
