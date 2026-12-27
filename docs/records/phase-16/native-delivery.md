# Phase 16.7 — Locked native workspace delivery

> **Historical record.** See the [author guide](../../guides/native-review.md#deliver-a-locked-native-workspace)
> and [native package contract](../../language/native-packages.md#offline-package-review-and-delivery)
> for current rules.

## Inventory and baseline

The earlier `generate-package` template accepted one library with
`bindings.h`, `bindings.c`, independent C units and ordinary local static
archives. Its provider pin required a literal package-local `.a` with
regular archive magic. A target placeholder or dynamic provider failed
there. Even with that restriction removed the publisher required an empty
dependency table. The older `stage` command copied a built application and
explicit libraries to a flat directory. Neither workflow shipped a locked
source graph and its runtime data.

| Input | Existing package driver | Workspace delivery |
| --- | --- | --- |
| Independent C units | Package-local headers, definitions and ordered include directories | Inventory active units and reached headers. Preserve the manifest and include directories. |
| Regular archives | Indexed COFF on Windows, ELF on Linux, Mach-O on macOS | Preserve the input and check it through the actual target link. |
| Thin and nested archives | Bounded capture and private driver preparation | Preserve the archive, referenced containers and objects in place. Pin their digests and ordered references. |
| Dynamic providers | Windows direct DLL, Linux shared object, macOS dylib | Inspect metadata and check declared native dependencies before staging sibling runtime copies. |
| Dependencies | Local path graph and application lock | Sibling packages with their original source paths and a locked application. |
| Platform selection | `{os}`, `{target}`, native selection rules and macOS framework settings | Resolve desktop placeholders and retain the existing framework settings. Conditional `native.select` is excluded. |
| Runtime data | Application chooses how to open files | Copy explicitly reviewed assets and notices at their original relative paths. |

[The fixture](../../../tests/harness/native_bundle_tests.py) builds a
`meo create cli consumer` project with two library packages. The
application depends on `adapter`. It calls a dynamically linked front
function and an independent C function. The front library calls the
shared provider in `base`. The independent unit also calls a transitive
unit and a function from a thin archive pointing at a nested container.
Each package has two include directories and its own `config.h`. Using
the second header or the other package's header changes the answer.
The data file contributes the final digit. The C unit closes the file
before interpreting input or returning an error.

The handwritten baseline supplies the three reserved binding files by
hand. It uses the same application lock and native inputs. A controlled
unresolved reference triggers the existing [driver trace](../../../driver/common/package_native.c)
and checks that failed linking preserves the executable. The generated
consumer repeats the control and compares all eight ordered unit, header
and library paths relative to the extracted root. Target selection and
include order are also observable in the build and answer.

## Linux link correction

The Windows handwritten project passed before the delivery changes.
On Linux the selected archive was present in the trace but the linker
reported an undefined `bonus` from the independent C unit. The partial
link had already finished resolving references from generated code. The
[final command](../../../driver/toolchain/clang_linux.c) had only shared
providers when [the host](../../../driver/host/linux/native_linux_link.c)
appended the units.

The final link and the strict shared-library check now include the same
sealed archive descriptors in manifest order when the active build has
independent units. The original partial link, provider witnesses and
unit-free command stay intact. The [one added state dependency](../../../scripts/architecture.edges)
reads the existing invocation's unit count. No file is reopened and
no new allocation, lock field, compiler API or language rule is needed.
The [command probe](../../../tests/fixtures/linux_toolchain_probe.c)
checks exact vectors and the minimum capacity with and without units.

## Publication and verification

The [review](../../../scripts/native_review.py) traverses the existing
local graph and replays the approved inspection. [Provider inspection](../../../scripts/native_providers.py)
uses metadata readers on the author host. The [publisher](../../../scripts/native_package.py)
checks the staged lock and links a reference to each reviewed symbol in a
throwaway copy. No vendor program runs during generation. The [delivery
code](../../../scripts/native_delivery.py) seals a separate receipt
and ZIP before committing the image and replacing `current.json`.

The receipt covers the target, compiler and tool fingerprints, version,
native configuration, provider metadata, review ID and every workspace
file except itself. Trust comes from an independently obtained expected
digest. Graph locking, byte verification and authentication have separate
roles. The tests verify a fresh extraction before running any client.

```text
python -B tests/harness/native_bundle_tests.py --compiler <meo> --report <scratch>/bundle.json
python -B tests/harness/native_delivery_tests.py --compiler <meo>
python -B tests/harness/native_analysis_probe.py --save <scratch>/analysis
```

Add `--llvm-root <install>` to the last command on Windows and
`--sanitize` on Linux and macOS. The test archives and extracts the
installed build payload using the release inventory. It verifies the
compiler and standard library manifest, removes ambient compiler, Python
and loader paths for consumer checks and uses only the installed toolchain.
This exercises the build payload independently of editor distribution
and release signing.

## Results

[Machine-readable evidence](native-delivery.json) records the selected
paths, failure cases, archive and receipt digests. The desktop hosts ran
sequentially. Windows and macOS accepted the handwritten graph with the
existing driver. Linux needed the final-link correction above. On all
three hosts the prior generator stopped at provider pinning before it
could publish the graph. The new review has two direct bindings, zero
generated C wrappers, zero manual decisions and zero exclusions.
The package authors supply the provider code and public Meo API.

| Host | ZIP bytes | Extracted bytes | Runtime copies included | Final tracked compiler bytes |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 71,012 | 208,265 | 130,048 | 0 |
| WSL Linux x64 | 19,804 | 44,765 | 21,136 | 0 |
| Experimental macOS arm64 | 13,794 | 163,254 | 100,384 | 0 |

Extracted bytes include the receipt, original native inputs, two sets
of runtime provider copies, sources and data. They exclude Meo itself
and build products created later. Sizes and hashes are for these samples.
The ZIP and receipt on each host reproduced exactly after moving the
same reviewed inputs. Rebuilding vendor binaries can change their bytes.

All hosts passed distribution verification, the quick tier, the ordinary
single-package and flat delivery controls, read-only check and LSP,
locked offline compilation, release and debug execution, `meo test` and
a separately published library consumed from C. The result was 42.
The [frozen ABI v2 clients](../../../tests/harness/native_frozen_clients.py)
also built and ran against their unchanged library contract.

Each host rejected 14 invalid inputs and recovered from two publication
failures. The controls changed an archive member, swapped libraries,
removed an imported symbol, substituted an invalid target, removed data,
edited a notice, source or lock, collided by case, escaped the workspace,
omitted a transitive provider, supplied conflicting providers, supplied
bitcode and introduced a link or junction. A forced receipt write failure
and an interruption before pointer replacement preserved the complete
old tree. Tests re-extracted that tree and ran its consumer successfully.
They also checked wrong expected digests, modified extracted data and a
missing runtime library.

The compiler analysis ledger peaked at 63,432 bytes and finished at zero
on each host, including four analysis and three reply allocation failures.
Linux and macOS instrumented the analysis probe with ASan and UBSan.
LeakSanitizer was enabled on Linux only. The
[Linux linker suite](../../../tests/harness/run_linux_native_library_tests.py)
also passed with `--asan`, including 22 allocation failures. Windows used
allocation accounting. These counters cover the native probes. They do
not measure the Python interpreter or arbitrary vendor allocations.
No new managed runtime state or foreign ownership rule was introduced.

## Limits

The profile covers a single reviewed binding package in a locked sibling
graph for one active desktop target. It excludes conditional `native.select`,
unlisted runtime plugin loading, direct bitcode and LTO. The macOS SDK
framework table uses existing platform support. The new graph test uses
dylibs and archives and does not exercise a GUI or a new framework.
The Windows test uses the installed build payload, without packaging the
debugger or editor as a release candidate. No signing, downloads, live
TCP or stress tests were performed.
