# Phase 15.2A — Static C archives on macOS

> **Historical record.** See the [package guide](../../language/native-packages.md#static-archives-on-macos-arm64)
> for current input requirements and the [installation guide](../../guides/installation.md)
> for toolchain setup.

## What the tests establish

The [project results](static-archives.json) contain compiler and input hashes,
outputs, rejected cases and artifact hashes before and after repair.
The [fixture](../../../tests/harness/native_archive_project_tests.py)
creates a CLI project and a sibling package. Only the independent C unit
calls the first archive. The selected function calls a second archive.
An unused member references a missing function, so extracting every
member would fail the build. The mixed case calls an additional shared
provider. Analysis and LSP leave the project unchanged.

| Installed compiler | Static release / debug / C client | Mixed release / debug | Rejections and rollback |
| --- | --- | --- | ---: |
| Windows x64, COFF | 10 / 10 / 10 | 12 / 12 with DLL | 15 |
| WSL Linux x64, ELF | 10 / 10 / 10 | 12 / 12 with shared object | 15 |
| Experimental macOS arm64, Mach-O | 10 / 10 / 10 | 12 / 12 with dylib | 15 |

All three passed the quick tier and distribution verification in sequence.
Windows used the installed 15.2 compiler because the driver changes are
Mac-specific. Linux and macOS used freshly extracted toolchains and passed
the project smoke check with Clang absent from PATH. The mixed exported
library also returned 12 to a C client on macOS. That additional client
case was Mac-only. Missing files, malformed archives, wrong target CPU,
missing definitions and duplicate providers each failed in release,
debug and library mode. Each mode rebuilt successfully after repair.

## Provider identity and lifetime

1. The [reader](../../../driver/host/macos/native_macos_libraries.c)
   retains the checked host slice in the build's snapshot set. No archive
   pathname is passed back to Clang for linking. Dylib records keep their
   existing install name and version checks.
2. The [link planner](../../../driver/host/macos/native_macos_link.c)
   compiles the generated code, anchors and selected C or IR units to
   memory. It captures the compiler runtime's host slice as another
   input for name collision checks. The [preparer](../../../driver/host/macos/native_macos_static.c)
   marks declared static definitions with private symbols. The markers
   add no undefined references. An uncalled provider can be absent only
   if its marker is absent too.
3. The [SDK reader](../../../driver/host/macos/native_macos_system.h)
   reads one libSystem stub, checks the embedded leaf library list and
   emits a 210,988-byte arm64 export stub on this SDK. It excludes weak,
   Objective-C and Darwin-specific alias entries. The link disables
   implicit standard libraries, default search roots and object-directed
   autolinking. A flat stub removes the need for an external reexport
   lookup. This avoids relying on the [earlier trace experiment](../audits/macos-lld-trace-audit.md)
   to certify which files the linker opened.
4. Objects and archives lose their temporary names before the driver
   writes the checked bytes. TAPI needs a name for the generated system
   stub. Only read descriptors pass to the child. The driver compares
   identities, lengths, modification and change times and contents,
   and checks vnode events for changes during the link. Debug symbol
   generation finishes while the object descriptors are still open.
5. The final image must contain matching provider and local marker code
   addresses. The driver checks dynamic imports, dependencies and library
   exports before publication. Mixed images retain deferred binding and
   signing. The private markers are absent from public library exports.
6. The driver reaps child processes, closes the event queue and input
   descriptors, removes the stub and releases object and runtime buffers.
   Prepared markers borrow the snapshot set until final verification.
   Failure releases partial state and returns to the same publication
   cleanup. The language runtime acquires no new managed objects.

The [Mac tests](../../../tests/harness/run_macos_package_tests.py)
replaced the original archive during linking, rewrote an input with
identical bytes, supplied an earlier competing definition and interrupted
the backend. The replacement left the captured result unchanged. The
other three cases preserved prior output. The interrupted child was
reaped. The [standalone tests](../../../tests/harness/run_macos_native_headers_tests.py)
also checked a universal archive, foreign CPU rejection and an archive
function named `getpid` returning its own sentinel.

## Failure accounting

| Mac probe | Allocation failures | I/O failures | Result |
| --- | ---: | ---: | --- |
| Application | 62 | 31 | Zero tracked allocations and unchanged descriptor set |
| Exported library | 70 | 39 | Zero tracked allocations and unchanged descriptor set |
| SDK reader | 4 | — | Zero tracked allocations and 13 malformed inputs rejected |

The separate [object snapshot probe](../../../tests/fixtures/macos_compile_snapshot_probe.c)
also passed six allocation failures, ten other failure paths and
interruptions by both SIGINT and SIGTERM. It checked signal restoration,
child reaping, descriptors and the output buffer.

The driver probe used AddressSanitizer with the allocation ledger and
stage and descriptor checks. The SDK probe used AddressSanitizer and
UndefinedBehaviorSanitizer. The Linux native planning probe also passed
96 allocation failures with sanitizers and leak detection enabled.
The Mac native planning probe passed 96 failures. These measurements
cover the exercised paths. They do not measure all allocations inside
Apple tools or third-party libraries.

## Limits

The implementation targets ordinary indexed BSD archives and the
supported macOS arm64 SDK layout. Thin archives, bitcode, unsupported
Mach-O metadata and static archives combined with SDK framework settings
are outside this verification. The existing strict native pinning option
still refuses native libraries. The driver trusts the host toolchain,
compiler selection and SDK. File checks do not provide an OS seal against
a hostile same-user process or pin dylibs after launch. No iOS, live
network, stress or public release tests ran.

## Reproduction

Start with the installed quick tier. Use an existing output directory
for the JSON report. On each host run the following command.

```text
python -B tests/harness/native_archive_project_tests.py --compiler <meo> --report <out>/archive.json
```

On macOS also run these commands from the source tree.

```sh
python3 -B tests/harness/run_macos_native_headers_tests.py --archive-only --compiler "$MEO" --cc /usr/bin/clang --reference-cc /usr/bin/clang
python3 -B tests/harness/run_macos_package_tests.py --archive-only --compiler "$MEO" --cc /usr/bin/clang --reference-cc /usr/bin/clang
clang -std=c99 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all tests/fixtures/macos_system_projection_probe.c -o "$OUT/tapi"
"$OUT/tapi" "$(xcrun --show-sdk-path)"
```
