# Phase 15.2C — macOS SDK compatibility

> **Historical record.** See the [package guide](../../language/native-packages.md#combining-archives-and-sdk-frameworks)
> for current SDK selection and the [platform matrix](../../architecture/platform-support.md#current-platform-matrix)
> for supported configurations.

## Real SDKs

The [15.2B baseline](framework-archives.md) covered one SDK. The
[project reports](sdk-compatibility.json) record this run's compiler,
archive, system stub and artifact hashes, resolved framework paths,
actual import providers and debug UUIDs. One arm64 Mac ran macOS 27.2.1
with Apple Clang 21.0.0 (clang-2100.4.1.1), target
`arm64-apple-darwin27.2.0`. The deployment minimum and SDK columns come
from each finished image's `LC_BUILD_VERSION`.

| Toolchain and SDK source | SDK | Deployment minimum | Projected libSystem bytes | Direct / mixed / AppKit only |
| --- | --- | --- | ---: | --- |
| Extracted Meo distribution, SDK copied from Xcode | 27.2 | 27.2 | 210,988 | 5 / 7 / 7 |
| External Apple Clang, Command Line Tools SDK | 26.5 | 26.5 | 205,434 | 5 / 7 / 7 |
| External Apple Clang, Command Line Tools SDK | 27.2 | 27.2 | 210,988 | 5 / 7 / 7 |

These are two SDK versions on one OS. Both 27.2 copies have the same
libSystem hash. The Mac also passed the standalone reader checks against
the Xcode installation. No execution on macOS 26.5 was tested.

- Both SDKs use a TAPI v4 `libSystem.tbd` alias to `libSystem.B.tbd`
  containing 40 documents. The root reports version `1356` in SDK 26.5
  and `1359.40.3` in SDK 27.2. The newer target lists include
  `arm64e.x1` metadata. The reader selects an explicit macOS arm64 slice
  first, then the existing arm64e compatibility slice. It excludes
  x1-only, Catalyst and Intel exports from the selected C symbol set.
- The [widget project](../../../tests/harness/native_framework_project_tests.py)
  creates a CLI application, an archive provider and a separate package
  with a C unit and framework declarations. Release, debug and an
  exported library with an independent C client produced the table's
  results. Each draw checked 64 RGBA bytes and balanced the three color
  spaces and two bitmap contexts acquired across two early exits and a
  successful draw.
- The final chained imports bound `CGContextFillRect` to CoreGraphics
  and `CFStringGetTypeID` to CoreFoundation. The mixed builds also bound
  `simple_add` to the vendor dylib. With only AppKit declared, both SDK
  symbols bound through AppKit. Each debug image matched its dSYM UUID.
- A separate mixed release build called `vDSP_vadd` through Accelerate,
  checked both vector elements and the final library ordinal, and
  returned `7`. The [framework reader](../../../driver/host/macos/native_macos_framework.h)
  follows Accelerate's nested vecLib documents and OpenGL's
  `Libraries/` documents inside the same captured stub. Neither layout
  authorizes an external dylib lookup. OpenGL and Metal export lists
  were inspected without starting a graphics context or GPU workload.

## Synthetic layouts and diagnostics

| Fixture | Expected outcome |
| --- | --- |
| [System umbrella](../../../tests/fixtures/macos_system_projection_probe.c) | Accept a versioned stub alone and a valid alias. Reject a dangling or malformed alias even when a valid versioned file exists. Check install name, packed versions and the exact three C exports. |
| [Framework graph](../../../tests/fixtures/macos_framework_projection_probe.c) | Resolve public aliases, a single version, a shared child, two embedded library layouts and a nested framework. Check the exact seven exports. Reject ambiguous versions, foreign targets, cycles, conflicting roots and escapes. |
| External compiler named `llvm/bin/clang` | Use the selected external SDK, including paths with spaces. Reject four deliberately bad inputs and rebuild with the real SDK. |

The external diagnostic fixture gives Clang the real headers and the
driver a private synthetic stub tree. A bad libSystem alias identified
the application manifest. A missing leaf, a foreign target and an
unknown TAPI version identified the requesting dependency's multiline
`meo.toml` entry, SDK, offending stub and reexport chain from Leaf to
Middle to Panel. The test compared prior hashes after each failed build.
The separate missing-framework case preserved the product in all three
build modes. Analysis and LSP left the project unchanged without Clang.

The [package planner](../../../driver/common/package_native.c) copies
the name and owning manifest path into one allocation and saves the
parsed string token's opening line. The staged inputs own this copy
through linking even when the original package graph has expired. The
[vendored parser change](../../../third_party/tomlc17/UPSTREAM) records
the line without scanning TOML a second time. The grammar, public
compiler interface, Meo ownership model and ABI are unchanged.

## Failure and lifetime checks

The [signal guard](../../../driver/host/macos/native_macos_stream.c)
covers the [archive operation](../../../driver/host/macos/native_macos_link.c)
from input capture through temporary file and descriptor cleanup.
Each child inherits the caller's original signal mask before execution.
Starting a child no longer clears a pending cancellation from staging.
The [driver probe](../../../tests/fixtures/macos_driver_allocation_probe.c)
interrupts a short write to the second named stub while both readers
are open. The [package harness](../../../tests/harness/run_macos_package_tests.py)
requires that the linker never starts in this case. It also interrupts
a running linker and checks that the child has been reaped.

| Probe | Allocation failures | I/O or read failures |
| --- | ---: | ---: |
| Framework application | 73 | 34 |
| Framework library | 81 | 42 |
| Archive-only application | 64 | 31 |
| Archive-only library | 72 | 39 |
| Framework graph | 27 | 32 |
| System reader | 5 | — |

Counts are per distinct sweep. Repeating a synthetic test on several
hosts or SDKs does not increase the count. The graph test covers partial
and final reads, shared dependencies and 16 invalid inputs. The system
test rejects 13 malformed stubs, an incompatible slice and a dangling
alias. The reader tests use AddressSanitizer and UndefinedBehaviorSanitizer.
The Mac driver uses AddressSanitizer with allocation, staging, descriptor
and signal checks. Both application and library recovered after cancellation
and fault injection with previous outputs intact. The instrumented paths
finished with zero live tracked allocations.

One earlier invocation of the Mac framework suite stopped in the
library portion. The captured excerpt omitted the first error. A
complete rerun with the same compiler passed, including the interrupted
library build and all library failure injections. The original cause
remains undetermined.

The graph owns its files, documents and export tables. Diagnostics borrow
names from this graph only until teardown. The independent projected
exports remain with the build's snapshots until image verification.
Cleanup releases the dependency graph, partial projections and any named
stubs on failed builds. The probes cover the resources under test. They
cannot measure every allocation inside Apple tools or framework code.

## Three-host verification

Windows x64, WSL Linux x64 and experimental macOS arm64 ran in sequence.
Each passed the quick tier, distribution verification, widget project and
[native planning probe](../../../tests/harness/native_contract_probe.py).
The planning probe injected 75 failures on Windows and 96 on each POSIX
host, with sanitizers and leak detection enabled on Linux. Windows used
a fresh staged compiler. Linux and Mac also tested extracted archives,
bundled Clang without a PATH compiler, two-archive projects and C-only
callers. The Windows and Linux widget controls used software rendering
and ignored the Mac-only framework settings. Both returned `5` in release,
debug and a C client and `7` in mixed release and debug builds. The
mixed C client was Mac-only.

No interactive window, iOS, live TCP or stress tests ran. macOS remains
experimental. These checks cover the selected TAPI v4 stubs, SDK versions
and Apple Clang. They do not certify arbitrary SDK layouts, all framework
exports, other Apple toolchains or direct Objective-C or Swift calls.

## Reproduction

Use the [installation guide](../../guides/installation.md) and an existing
report directory. Run the portable widget test with the installed compiler
on each host. On the Mac, first unset `MEO_CLANG` and `SDKROOT`.

```text
python -B tests/harness/native_framework_project_tests.py --compiler <meo> --report <out>/widget.json
```

For the external variants, set `MEO` to the extracted compiler and `OUT`
to the output directory. Use the installed SDK directory for each run.

```sh
for version in 26.5 27.2
do
  SDKROOT="/Library/Developer/CommandLineTools/SDKs/MacOSX$version.sdk" \
    MEO_CLANG=/usr/bin/clang python3 -B tests/harness/native_framework_project_tests.py \
    --compiler "$MEO" --report "$OUT/external-$version.json" || exit 1
done
python3 -B tests/harness/run_macos_package_tests.py --framework-archive-only --compiler "$MEO" --cc /usr/bin/clang --reference-cc /usr/bin/clang
python3 -B tests/harness/run_macos_package_tests.py --archive-only --compiler "$MEO" --cc /usr/bin/clang --reference-cc /usr/bin/clang
```

The framework suite runs both standalone SDK probes with the selected
SDK. To repeat the reader checks independently, compile the two C fixtures
in the synthetic table with `-std=c99 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all`.
Run each with an absolute SDK path on the Mac or with no argument for the
synthetic cases alone on Linux.
