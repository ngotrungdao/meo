# Phase 10.1 native package audit

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

Revision 45 has two distinct discovery problems. Eight network operations exist only in readiness metadata. Unicode already has checked private C declarations in std.text, but the implementing headers live in a separate private dependency. Preserve both call paths as controls for [10.2](../../history/legacy-roadmap.md#102--define-the-native-package-contract). This audit changes no shipped code or syntax.

## 10.1.1 Frozen pairs

Clean HEAD `940f92be6c815589cf6bd390e64532d4b2b13798` before adding the audit harness and documentation. Git tree IDs are `3a9d921d6132bf81d4f69aa87c11af16cca9f4b9` (compiler), `a24040362a56ae88636493fc880054821d82977c` (stdlib) and `c927424844af3eb0971ee96f38b6baf3e60b3321` (scripts).
The local transfer archive `source.tgz` includes compiler, scripts, stdlib, tests, third_party and examples including local build inputs. SHA-256 on both ends was `958bc0554956be5365e5887421a1b7151a2395e69d6769fc19f6faf574277c24`. Use Git IDs to reproduce tracked sources.

| Host | Python | Compiler toolchain | Compiler SHA-256 | Staged library SHA-256 |
| --- | --- | --- | --- | --- |
| Windows | 3.15.2 | clang version 23.1.5 | 53eb8ddd568ec94a0d67b6d6e9aa3d35230dbf276d3ced328f7e066db8e6c5fa | 2c5eccb05e809778b2f99b199971e3d1c57525e77c183d4b85e71e47a720ef52 |
| WSL | 3.14.4 | Ubuntu clang version 21.1.8 | 3f8af2fdef6fbb8bc38793415f5922649a0ea592c99f06a0b148f0b3cbab8d9c | 98bc32ee703b41d0686edc287098167549c92cef1e24f4719a4a4fe94fb706b6 |
| macOS | 3.9.6 | Apple clang version 21.0.0 | f8fcad7b113081c0a48575e141163222b6019db758002d1ffa377299615f603e | 98bc32ee703b41d0686edc287098167549c92cef1e24f4719a4a4fe94fb706b6 |

Library digest covers the sorted `library.sha256` file. All 57 package files match. Only the generated `.meo-stdlib` marker uses CRLF on Windows. Keep the entire pair together.

Build from the checkout on Windows x64 and WSL x64, and from the extracted archive in `$HOME/meo-baselines/10.1-940f92b` on macOS ARM64. [build.py](../../../scripts/build.py) supplies C99, -O2 and -Wall, the MinGW target, sysroot and LLD on Windows (`--no-default-config --target=x86_64-w64-windows-gnu -rtlib=libgcc -static -Wl,--dynamicbase -lshell32 -ladvapi32 -lntdll`), LLD on Linux and the platform toolchain on macOS.

```
python scripts/build.py --llvm-root tiny/phase9/9.5/windows --output-dir tiny/phase10/10.1-940f92b/windows
wsl python3 scripts/build.py --clang /usr/bin/clang --output tiny/phase10/10.1-940f92b/linux/meoc
python3 scripts/build.py --clang /usr/bin/clang --output install/meoc
```

Rollback by selecting the untouched compiler beside its staged stdlib. No global install changed. For a fresh rebuild run `git worktree add --detach ../meo-r45 940f92b` and repeat the matching build with a fresh output directory and the original absolute toolchain path.

```
tiny/phase10/10.1-940f92b/windows/meoc.exe --emit-c main.meo rollback.c
wsl tiny/phase10/10.1-940f92b/linux/meoc --emit-c main.meo rollback.c
$HOME/meo-baselines/10.1-940f92b/install/meoc --emit-c main.meo rollback.c
```

## 10.1.2 Public and private surface

The [source inventory](phase-10-inventory.md) maps 96 public declarations and ten accessible members to 109 private extern declarations and definitions. Apply the following contracts to its rows. [providers.toml](../../../stdlib/providers.toml) lists six public providers. Validate explicit imports even when unused. Resolve native files from live externs, selected blocks and transitive dependencies within each package. A declaration alone does not retain every sibling.

| Package and selection | Lifetime and failure contract |
| --- | --- |
| [console](../../../stdlib/console/meo.toml), 9 entries / 12 externs | Borrow buffers for direct calls. Async jobs retain storage through acknowledgement. ConsoleError carries operation, status and byte progress. Never replay uncertain output. |
| [filesystem](../../../stdlib/filesystem/meo.toml), 19 / 21 | Preserve [per-operation failure guarantees](../audits/filesystem-audit.md), FileError and scoped handle release. Keep worker staging private until validated handoff. |
| [process](../../../stdlib/process/meo.toml), 14 / 17 | Preserve nullable lookup and exit results, ProcessError and direct ChildProcess ownership. Keep pipe buffers borrowed, disarm waits before releasing the child and retain reaping responsibility. |
| [native](../../../stdlib/native/meo.toml), 4 / 2 | Utf8Decoder owns pending state. Validate bounds and report NativeStringError reason and offset. No view escapes. |
| [net](../../../stdlib/net/meo.toml), 1 / 0 | NetworkError is the sole public source declaration. See the ownership and readiness table below. |
| [text](../../../stdlib/text/meo.toml), 59 / 57 | Borrow input, track owned output before writes. Preserve nullable tryParse results, ConversionError for failed strict conversions and NativeStringError for invalid encoding ranges. Resolve [default methods](../../../stdlib/default-bindings.toml) and the 12 private scalar, five template and one join roles lazily. |

Additional metadata-only spellings come from [conversions.toml](../../../stdlib/native/conversions.toml). NativeBuffer.readUtf8(int64 offset, int64 length) returns string. NativeBuffer.writeUtf8(string text, int64 sourceOffset, int64 destinationOffset) returns int64 bytes written. Unsafe copyUtf8Z(int64 bound) returns string from a bounded pointer or open resource. All three are synchronous. Preserve range, utf8, null, bound, unterminated and closed reasons as applicable. See [syntax](../../language/syntax.md) and [native packages](../../language/native-packages.md).

## 10.1.3 TCP trace

The [frozen manifest declaration](../../../tests/fixtures/net_legacy.toml) supplied provider meoNet, both owner names and all operations. [Module loading](../../../compiler/src/core/compiler_modules.c#L501) parses seven shapes. [Semantic analysis](../../../compiler/src/sema/sema_expressions.c#L149) binds methods by owner. [C emission](../../../compiler/src/lowering/emit_c_builtin_receiver.c#L155) checks the receiver and orders operands. The final column gives Windows `audit/tcp.c` call sites. Timeouts below are optional int64 values.

| Manifest shape and call | Result and effect | Runtime and [TCP adapter](phase-10-tcp-native.md) | C line |
| --- | --- | --- | --- |
| open listen(string address, int64 port) | owned TcpListener, sync | meo_ready_create / meoNetListen | 9057 |
| openWait connectAsync(string address, int64 port, timeout) | owned TcpStream, may suspend | meo_ready_create / meoNetConnect | 9566 |
| derive TcpListener.acceptAsync(timeout) | independent owned TcpStream, may suspend | meo_ready_create / meoNetAccept | 9109 |
| query TcpListener.localPort() | int64, sync | meo_ready_query / meoNetPort | 9072 |
| close TcpListener.close() | void, sync | meo_ready_close / meoNetRelease | 9342 |
| close TcpStream.close() | void, sync | meo_ready_close / meoNetRelease | 9326 |
| read TcpStream.readAsync(NativeBuffer buffer, int64 offset, int64 length, timeout) | int64, may suspend, writable lease | meo_ready_transfer / meoNetRead | 9170, 9237 |
| write TcpStream.writeAsync(const NativeBuffer buffer, int64 offset, int64 length, timeout) | int64, may suspend, read lease | meo_ready_transfer / meoNetWrite | 9615 |

[Readiness runtime](../../../runtime/async/readiness_runtime.h#L295) guards acquisition and partial initialization. A pending step registers interest, waits via meo_io_wait_ready and retries according to phase and deadline. Keep the owner and buffer live through final access. On completion, cancellation or unwind, disarm and drain before release. Explicit close and scope exit share one release path. Route failures through the package error adapter. Preserve [direct ownership](../../language/ownership.md), copy and escape rejection, and [asynchronous cleanup](../../language/async-runtime.md). The independent Signal fixture exercises generic factories without sockets.

## 10.1.4 Unicode trace

This trace describes revision 45. Header links follow the [revision 46 move](phase-10-unicode.md).

[case.meo](../../../stdlib/text/src/text/case.meo) and [normalization.meo](../../../stdlib/text/src/text/normalization.meo) call private externs directly. [std.text](../../../stdlib/text/meo.toml) depends on ../textcase. [Package resolution](../../../driver/common/package_graph.c#L618) and [native selection](../../../driver/common/package_native.c#L340) follow reachable symbols into [the old textcase selection matrix](#1014-unicode-trace). Windows `audit/unicode.c` calls meo_text_to_upper at 17084, meo_text_lower_locale at 17153, meo_text_equal_fold at 17213 and meo_text_nfc at 17280. Word title helpers remain absent.

| Header | Selection roots (omit meo_text_ prefix) |
| --- | --- |
| [native/output.h](../../../stdlib/text/native/unicode/output.h) | to_lower, to_upper, to_title, lower_locale, upper_locale, title_words, title_words_locale, equal_fold, nfc, nfd, nfkc, nfkd |
| [native/unicode_case_data.h](../../../stdlib/text/native/unicode/unicode_case_data.h) | to_lower, to_upper, to_title, equal_fold, lower_locale, upper_locale, title_words, title_words_locale |
| [native/unicode_case.h](../../../stdlib/text/native/unicode/unicode_case.h) | to_lower, to_upper, to_title, equal_fold, lower_locale, upper_locale, title_words, title_words_locale |
| [native/combining.h](../../../stdlib/text/native/unicode/combining.h) | lower_locale, upper_locale, title_words, title_words_locale, nfc, nfd, nfkc, nfkd |
| [native/locale.h](../../../stdlib/text/native/unicode/locale.h) | lower_locale, upper_locale, title_words, title_words_locale |
| [native/word_data.h](../../../stdlib/text/native/unicode/word_data.h) | title_words, title_words_locale |
| [native/words.h](../../../stdlib/text/native/unicode/words.h) | title_words, title_words_locale |
| [native/normalization_data.h](../../../stdlib/text/native/unicode/normalization_data.h) | nfc, nfd, nfkc, nfkd |
| [native/normalization.h](../../../stdlib/text/native/unicode/normalization.h) | nfc, nfd, nfkc, nfkd |

[Case generation](../../../scripts/generate_unicode_case.py) supplies unicode_case_data.h. [Extension generation](../../../scripts/generate_unicode_extensions.py) supplies word and normalization data. Keep Unicode 17 tables, exact equality, explicit normalization and locale behavior together. [embed_basic.py](../../../scripts/embed_basic.py) captures resolver-free inputs in `compiler/src/embedded_basic.h`. Installed builds stage the package tree separately. Consumers to recheck after moves include the provider catalog, private dependency and package replacement probes, default, scalar, template and join binding tests, the contains declaration probe, std boundary audit, embedded native and standard package fixtures and generator tests. Full Unicode conformance remains a migration gate.

## 10.1.5 Retained compiler rules

Search `rg -n 'TcpListener|TcpStream|meoNet|std\.net|meo_text_|textcase' compiler scripts -g '!embedded_basic.h'`. Only generator paths name textcase. Inspect the generated snapshot separately. Searching for names alone misses these rules.

| Location | Guarantee and retained coupling | Regression control |
| --- | --- | --- |
| [compiler_modules.c](../../../compiler/src/core/compiler_modules.c#L54), [package graph](../../../driver/common/package_graph.c#L258) | Default declarations still require module text and template role identity. Keep no-import method resolution, type checks, evaluation order and omission of dead helpers. | string_method_tests.py, check_text_boundary.py, check_template_bindings.py |
| [compiler.h](../../../compiler/include/compiler.h), [host audit](../phase-9/phase-9-host-services.md) | Bits 1 and 2 protect weak collection behavior, 4 and 8 select filesystem and process support, 16 stays reserved and 32 selects child support. Keep layout and cleanup available when needed. | runtime_selection.py, standard_package_tests.py, process_reactor_tests.py |
| [module adapters](../../../compiler/src/core/compiler_modules.c#L697) | Private raiseRuntimeError must contain the checked throw. Conversion metadata binds bounded storage operations by spelling and receiver. Preserve unsafe and open checks. | embedded_native_tests.py, standard_package_tests.py |
| [readiness shapes](../../../compiler/src/core/compiler_modules.c#L501), [runtime](../../../runtime/async/readiness_runtime.h#L356) | Factory arguments and fixed shapes determine suspension, direct ownership and buffer access. Keep scheduling generic. | check_ready_factory.py, tcp, tcp_async, tcp_flow |
| [live externs](../../../compiler/src/core/compiler_modules.c#L248), [native rules](../../language/native-packages.md) | Preserve provider identity, checked signatures, transitive selection and snapshot parity. | package_independence_tests.py, check_phase95_private_dependency.py, run_phase9_compiler_probe.py |

## 10.1.6 Executable baseline

Run [phase10_baseline.py](../../../tests/harness/phase10_baseline.py) with `--compiler <pair>/meoc --cc /usr/bin/clang --save <pair>/audit`. On Windows use meoc.exe and `tiny/phase9/9.5/windows/llvm/bin/clang.exe`. The audit directories beside the frozen binaries retain six source files, emitted C, library listing and report.json per host. They are local artifacts. Temporary source paths can affect C hashes and sizes.

Median of three fresh processes per case, milliseconds including startup. Peak is compiler working set on Windows or RSS on POSIX. Compile/link uses C99 without optimization, -lm and Windows TCP -lws2_32. A separate runtime validation probe counts allocation attempts. TCP counts depend on scheduling and partial reads.

| Host | Program | Emit ms | Compile/link ms | Run ms | Peak KiB | C bytes | Exe bytes | Attempts |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Windows | empty | 38.64 | 726.15 | 671.09 | 9304 | 167903 | 32256 | 0 |
| Windows | storage | 31.78 | 744.83 | 511.76 | 9360 | 168659 | 34304 | 0 |
| Windows | console | 45.11 | 755.69 | 531.82 | 10252 | 216407 | 56320 | 9 |
| Windows | unicode | 39.56 | 849.49 | 585.27 | 9812 | 537367 | 283648 | 4 |
| Windows | tcp | 49.52 | 724.67 | 859.56 | 10476 | 384239 | 142848 | 189 |
| Windows | signal | 49.41 | 707.43 | 650.81 | 10464 | 371276 | 128000 | 100 |
| WSL | empty | 3.0 | 272.94 | 1.27 | 3384 | 167787 | 23080 | 0 |
| WSL | storage | 2.96 | 237.77 | 1.11 | 3384 | 168543 | 23432 | 0 |
| WSL | console | 8.03 | 262.12 | 1.2 | 4640 | 215043 | 47168 | 9 |
| WSL | unicode | 5.48 | 374.82 | 1.3 | 4236 | 536511 | 276160 | 4 |
| WSL | tcp | 10.64 | 429.56 | 8.21 | 4824 | 382059 | 126792 | 194 |
| WSL | signal | 9.44 | 393.14 | 23.0 | 4728 | 369420 | 115976 | 100 |
| macOS | empty | 3.65 | 49.85 | 25.68 | 2544 | 167995 | 52344 | 0 |
| macOS | storage | 4.17 | 51.03 | 30.79 | 2576 | 168751 | 52648 | 0 |
| macOS | console | 8.78 | 60.55 | 32.51 | 4016 | 216083 | 72312 | 9 |
| macOS | unicode | 6.37 | 82.83 | 33.39 | 3888 | 537343 | 303240 | 4 |
| macOS | tcp | 9.82 | 102.81 | 36.57 | 4288 | 384035 | 134056 | 227 |
| macOS | signal | 14.08 | 101.81 | 64.87 | 4272 | 372748 | 132056 | 100 |

The harness checks stdout and stderr, byte length and console write presence, the four Unicode targets, TCP callbacks and Signal create/release. Only TCP and Signal need shared ready close. It checks mutual omission of the provider-specific groups and absence of word title. TCP transfers 8 MiB over loopback and exercises cancellation. Signal uses a disposable provider. All three hosts returned exit 1 for each invalid variant and preserved the preceding C digest.

| Case | Diagnostic |
| --- | --- |
| empty | `main.meo:2: expected an identifier, got ''` |
| storage | `main.meo:2: string method 'byteLength' expects 0 argument(s)` |
| console | `main.meo:2: expected string, got bool` |
| unicode | `main.meo:2: string method 'normalizeNFC' expects 0 argument(s)` |
| tcp | `main.meo:2: TcpListener requires a direct factory initializer` |
| signal | `main.meo:2: waitFor requires a strong Signal local initializer` |

### Verification and limits

Run the baseline again with `--audit-saved` to verify C digests and inject failures without changing the timing report. Each entry below counts positions tested **in each mode**, once and persistently. The sweep measures its own unperturbed run. The macOS TCP run measured 224 compared with 227 in the earlier timing report. Empty and storage made zero attempts.

| Host | Saved console | Saved Unicode | Saved TCP | Saved Signal | tcp | tcp_async | tcp_flow |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Windows | 9 | 4 | 189 | 100 | 94 | 122 | 189 |
| WSL | 9 | 4 | 194 | 100 | 94 | 122 | 194 |
| macOS | 9 | 4 | 224 | 100 | 96 | 122 | 256 |

[Allocation accounting](../../../tests/fixtures/allocation_probe.c) checked cleanup with MEO_RUNTIME_VALIDATE. [TCP drain](../../../stdlib/net/native/reactor.h) joined the reactor and required zero live sockets. [Signal](../../../tests/fixtures/ready_signal.h) required zero live handles and armed subscriptions on drain and rejected release while armed. These checks do not provide independent OS counts for every worker or pending operation. The Windows TCP probe emitted a Winsock include-order warning.

Additional runs used the same compiler and C driver via `--compiler` and `--cc` unless noted. Scripts are in [harness](../../../tests/harness) or [fixtures](../../../tests/fixtures).

- `check_ready_factory.py` passed typed factories, direct initialization, timeout, cancellation, disarm, release and 100 positions in each mode on each host.
- `run_runtime_cases.py --scratch <audit> --async-audit --test-case tcp tcp_async tcp_flow` produced the last three columns. With `--scratch <audit> --test-case unicode_extensions unicode_temporary_cleanup string_method_contract console_print`, each host passed 18, 30 and 20 positions in each mode respectively and 120 console failures.
- `string_method_tests.py --owned-trim` passed 58 methods and 73 diagnostics. `check_phase95_private_dependency.py` (compiler only) and `check_text_boundary.py` verified helper replacement, omission, rejection, restoration and snapshot freshness. `run_phase9_compiler_probe.py --run-generated` (C driver only) passed resolver-free execution and compiler cleanup at 20 fault positions.
- `package_independence_tests.py` passed on all hosts, including renamed readiness owners, provider replacement and failed build preservation. The initial Windows run failed to replace argapp.exe (error 5) and preserved the executable. An unchanged full rerun in a fresh temporary directory passed. The cause remains unconfirmed.
- Windows `standard_package_tests.py` passed with 52 handles stable through 1,140 compiler/package and 187 revision-mismatch failures. Windows used allocation and handle accounting. No Windows sanitizer run.
- On WSL and macOS compile each saved C file with `clang -std=c99 -DMEO_RUNTIME_VALIDATE -fsanitize=address,undefined -fno-omit-frame-pointer <case>.c -lm -o <case>.asan`. All six passed on each host. WSL enabled leak detection. ASan warns about incomplete makecontext/swapcontext support. macOS used separate unsanitized `leaks --atExit -- ./<case>.check` runs with zero leaked bytes for each case.
- `run_c_export_sanitizers.py --cc /usr/bin/clang --sanitizers` passed C/C++ ABI and allocation checks on both POSIX hosts. Controls detected use after free and signed overflow on both and a leak on WSL. WSL `run_linux_core_tests.py --cc /usr/bin/clang` passed. On all three hosts `allocation_probe.c` built with `-DALLOCATION_PROBE_SELF_TEST` passed cleanly and rejected the deliberate seven-byte leak with status 98.

These are revision 45 observations for future comparisons. The inventory is a source snapshot. Recheck selection in emitted C after any move. Broader compatibility and performance sign-off remain in Phase 10.
