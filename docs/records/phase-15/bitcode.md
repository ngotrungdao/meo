# Phase 15.2E — Offline LLVM bitcode preparation

> **Historical record.** See the [package guide](../../language/native-packages.md#preparing-llvm-bitcode-offline)
> for the current author workflow and the [platform matrix](../../architecture/platform-support.md#current-platform-matrix)
> for supported configurations.

## Producer and optimization limits

The [author tool](../../../scripts/prepare_bitcode.py) ran with three
installed Meo distributions. The [reports](bitcode.json) contain exact
compiler and input hashes, per-member definitions and references, output
hashes, conversion options, negative cases and the Mac image comparison.

| Author host | Clang producer | Bitstream identification | Consumer evidence |
| --- | --- | --- | --- |
| Windows x64 | MSYS2 Clang 23.1.8 | `LLVM23.1.8` | Mach-O reader passed. The Windows driver rejected the foreign archive and preserved the executable. |
| WSL Linux x64 | Ubuntu Clang 21.1.8 (6ubuntu1) | `LLVM21.1.8` | Mach-O reader passed under ASan, UBSan and leak detection. The Linux driver rejected the foreign archive and preserved the executable. |
| Experimental macOS arm64 | Apple Clang 21.0.0 (clang-2100.4.1.1) | `APPLE_1_2100.4.1.1_0` | Native applications and a C client ran on macOS 27.2.1 with the bundled 27.2 SDK. |

Each host produced its own input using `-target arm64-apple-macos11
-std=c17 -O0 -ffp-contract=off -emit-llvm -c`. All three emitted
`arm64-apple-macosx11.0.0` and data layout
`e-m:o-p270:32:32-p271:32:32-p272:64:64-i64:64-i128:128-n32:64-S128-Fn32`.
The object minimum is macOS 11.0. This run provides no evidence of
application support on macOS 11.

The [metadata reader](../../../scripts/bitcode_ir.py) checked the original
module before Clang could replace its target fields. Apple uses its own
identification scheme. The tool generates a reference module with the
installed Clang and requires its exact bitstream identifier, producer,
data layout and function attributes. It limits accepted IR to ordinary
straight-line scalar functions. These checks cannot authenticate how an
input was produced. Use a trusted producer and review the original C.

The first Linux run discovered that two invocations using the same `step.c`
with `-O0` produced byte-identical files for `-emit-llvm -c` and
`-flto=full -c`. Apple Clang produced different serialized bytes but
identical decoded IR. The Windows build emitted additional function
metadata for full LTO. The regression compares each pair using the same
filename and decoder flags. Where the ordinary IR was identical, a
separate `-flto=full -funified-lto` fixture supplied an observable LTO
marker. All hosts rejected marked full LTO and ThinLTO. Unmarked ordinary
modules are compiled separately regardless of the original command.
There is no direct bitcode link, whole-program analysis or LTO backend.

## Native and prepared products

The [portable suite](../../../tests/harness/native_bitcode_tests.py)
created a CLI consumer and prepared `step` alone, then an indexed archive
where `chain` calls `step`. It exercised both bare and wrapped bitcode.
On Windows, LLVM `llvm-ar` 23.1.5 also produced GNU and Darwin input
archives. Both yielded the same prepared bytes as the fixture. The
[input reader](../../../scripts/bitcode_input.py) resolves symbols by
member header offset and never treats member names as filesystem paths.

The [object verifier](../../../scripts/bitcode_macho.py) checked the
converted objects and the final indexed archive, including Mach-O platform,
sections, relocation bounds, strong definitions and direct calls. All
references resolved inside the archive. The objects required no external
runtime imports. Normal Meo and system runtime dependencies of a linked
application still apply. A [separate C probe](../../../tests/fixtures/native_bitcode_probe.c)
ran the driver's target, definition and provider-reference checks on the
published archive on all three hosts.

The [Mac project](../../../tests/harness/native_bitcode_project_tests.py)
built a native control and prepared equivalents from identical C sources.
One module added one to an integer. A two-member archive called a separate
function that multiplied two doubles and added a third. The test copied
only the headers and native archives to each dependency, removed the
author workspace and relocated the created projects. Builds used
`--locked --offline` after `meo update`, with an empty command search
directory. Analysis and LSP succeeded without Clang or project changes.

| Check | Result for both controls |
| --- | --- |
| Release and debug executables | `42` and three true comparisons. Signed overflow in Meo exited with status 1 and the same arithmetic diagnostic. The 16 exported names agreed in each mode. |
| Floating point | Ordinary result `3.25`, separate multiply and add rounded to zero instead of the fused result `-2^-54`, and negative zero retained its sign. |
| Debug information | Each executable matched its own dSYM UUID and had a Meo debug map. |
| C client | Eight library exports and the generated header matched. An overflowing call returned `MEO_FATAL`, the next call returned `MEO_FAILED`, the output sentinel survived and context destruction succeeded. |
| Rollback | A conflicting header and a direct bitcode archive each failed in all three modes. Six failures left the prior product hashes and file sets intact. All repairs passed. |

## Conversion cost and size

Times are milliseconds for one observed run of each small fixture.
Conversion covers Clang code generation only. Preparation also includes
capture, reference generation, header and IR checks, tool hashing and
archive verification up to publication. These are observations, not
performance thresholds.

| Host | One module conversion / preparation | Two modules conversion / preparation | Hashed Clang files, bytes | Installed toolchain, bytes |
| --- | ---: | ---: | ---: | ---: |
| Windows | 42.332 / 603.145 | 79.639 / 687.122 | 213,935,509 | 559,845,680 |
| WSL Linux | 32.134 / 466.267 | 64.453 / 476.456 | 199,013,920 | 323,159,184 |
| macOS | 11.853 / 147.109 | 23.909 / 172.082 | 124,520,577 | 1,137,166,010 |

The hashed set includes the launcher, compiler executable and applicable
Clang and LLVM libraries in the receipt. The toolchain column sums regular
files under `llvm` and `mingw`, including any SDK, excluding symlinks.
The ordinary portable fixtures produced 712-byte and 1,384-byte archives.
The separate Mac arithmetic fixtures took 11.945 and 23.825 ms for code
generation. The author scripts add no tools to the consumer distribution.

## Failure and lifetime checks

Each host rejected 17 invalid inputs, including a stale index, mixed
native and bitcode members, truncation, a foreign target, an incompatible
producer, unsupported optimization, an unexpected import and conflicting
signatures. Additional checks rejected a mismatched data layout, wrong
native CPU and incomplete object. Failure diagnostics identify the input
and the offending member or metadata position when available.

| Resource | Acquisition, borrow and final release |
| --- | --- |
| Captured input | Open regular files, read once, compare metadata and close. Subsequent passes use immutable bytes. Replacing both input files before code generation left the output and receipt unchanged. |
| Decoder and verifier | The current invocation owns module bytes, signature maps and rebuilt archive. Temporary views expire with verification. No compiler context, runtime task or callback retains them. |
| Clang child | Each invocation owns three temporary streams for input, output and diagnostics. No child pipes are required. On failure or cancellation, kill any live child and wait before closing streams. Restore signal handlers on CLI exit. |
| Publication | A private sibling directory receives the archive, header and receipt. Flush, sync and read back each file. Rename the complete directory once. On rejection remove partial files and the directory. Never replace an existing publication. |
| Meo and client | The ordinary build pipeline keeps the existing owner and lock. The C client destroys its context after success and fatal arithmetic failure. No Meo syntax, ownership, arithmetic or ABI change was needed. |

The [fault harness](../../../tests/harness/native_bitcode_faults.py)
injected 27 `MemoryError` failures at owned boundaries, four short writes,
a real Clang failure and cancellation with a launched child on each host.
It reused captured compiler outputs for unrelated failure points and used
real compiler runs for acquisition, child failure and repair. Each host
reaped 17 tracked children, restored its handle count and retained zero
tracked invocations. The harness checked 182 closed streams on Windows,
186 on WSL and 178 on macOS, including its comparison reads. The separate
native plan probe recovered from 75 failed allocations on Windows and
96 on each POSIX host with zero live tracked allocations.

These measurements cover the tested Python ownership boundaries, file
handles, child processes and instrumented native allocations. They do not
count every internal allocation in Python, Clang or the operating system.
No stress, live TCP or interactive GUI tests ran.

## Reproduction

Use an installed toolchain from the [installation guide](../../guides/installation.md)
and an existing report directory. Clear `MEO_CLANG` and `SDKROOT`.

```text
python -B tests/harness/native_bitcode_tests.py --compiler <meo> --report <out>/author.json
python3 -B tests/harness/native_bitcode_project_tests.py --compiler <meo> --report <out>/macos-project.json
```

The second command requires macOS arm64. Add `--llvm-ar <llvm-ar>` to
the first for the real archive writer comparison or `--sanitize-cc
/usr/bin/clang` for the Linux sanitizer probe.
