# 9.8 — Standard provider discovery

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

Install the compiler and stdlib at revision 45 together. The language,
public C ABI and project lock format are unchanged.

## 9.8.1 — Adding an installed provider

[providers.toml](../../../stdlib/providers.toml) is the public import list.
The distribution ships filesystem, native, console, process, net and
text. Only the listed entry modules are public. The textcase dependency
has a manifest but no public entry. A new installed provider needs no
compiler rebuild. To add `std.sample` to an installed distribution, add
`sample = "all"` under `[providers]` and create these two files.

`stdlib/sample/meo.toml`

```toml
[package]
name = "sample"
kind = "library"
stdlib_revision = 45
```

`stdlib/sample/src/sample/api.meo`

```meo
module sample;
public int64 answer() { return 42; }
```

Use `import std.sample;` and `sample.answer()`. Keep any private sibling
off the list and declare it under the provider's ordinary local
`[dependencies]`. Make durable changes in the distribution sources since
rebuilding replaces a managed installation.

Version 1 keys match `[a-z][a-z0-9_]{0,127}` and exclude `std` and
`builtin`. One key identifies the directory, manifest, entry module and
both import spellings. The two special feature gates preserve filesystem
and process disable flags. The installed gate must match the embedded
contract. Additions outside the snapshot use `all`. Native OS and target
selection stays in the package manifest.

The catalog designates the default declaration and conversion providers.
[default-bindings.toml](../../../stdlib/default-bindings.toml) retains the
method and private role mappings used by the compiler. A new public entry
does not acquire any implicit method, intrinsic type or host capability.

## 9.8.2 and 9.8.3 — Graph ownership

The [graph](../../../driver/common/package_graph.c) opens the
catalog inside the canonical installed root on demand. It retains the
parsed document, indexes providers in catalog order and allocates import
slots only for importing packages. Each distinct edge occupies at most
one slot. Graph teardown frees import arrays, providers, catalog, binding
index and package storage on success and failure. The compiler arena owns
the standard identities for one compilation.

Standalone native traversal starts in catalog order. A package visits its
sorted declared dependencies before its first-use standard imports. The
existing native ordering pass handles shared dependencies. No standard
edge enters the project lockfile. Only requested providers open manifests.
Their dependencies must remain inside the installed tree. Explicit imports
validate entry modules even when unused. Module sources and conditional
native inputs retain their independent lazy loading rules.

## 9.8.4 and 9.8.5 — Import contracts and snapshot

| Host | std | builtin |
| --- | --- | --- |
| Installed CLI | Installed catalog | Same installed identity |
| Scoped C resolver | Qualified resolver request and bare module load | Embedded compatibility provider |
| Resolver-free C host | Generated snapshot | Same snapshot |

A rejected resolver request fails the compilation. A local module with the
same leaf has its own owner. Existing V1 dead-call compatibility declarations
remain available when the installation is absent. Any live call requiring
an absent installed provider fails.

Run `python scripts/embed_basic.py` after distribution changes. The
[generator](../../../scripts/embed_basic.py) follows the catalog for public
sources, gates, readiness, native includes and conversion policy. It
shares default units by stem and follows manifest dependencies for the
default provider's selective native inputs. The build compares the
generated header to a fresh rendering. A separately installed addition
becomes available to resolver-free callers only after snapshot regeneration
and a rebuild. This snapshot does not bundle arbitrary linked libraries.

## 9.8.6 and 9.8.7 — Regression tests

[check_provider_catalog.py](../../../tests/harness/check_provider_catalog.py)
copies the compiler and distribution to a temporary tree, adds a public
package with eight standard imports and a private sibling, compiles and
runs it, checks both spellings, then removes the public entry. It also
covers local namesakes, invalid or missing metadata, duplicate entries,
revision mismatch, missing modules, visibility conflicts, cycles,
containment, lazy reads and preservation of existing output.

[stdlib_distribution.py](../../../tests/harness/stdlib_distribution.py)
checks scoped resolver rejection, snapshot aliases, native dependency
selection, ordinary namesakes, staging and publication rollback.

## 9.8.8 — Verification and costs

The following checks passed on Windows x86-64, Linux WSL x86-64 and
macOS arm64 with matched revision 45 builds.

- Run `check_provider_catalog.py`, `stdlib_distribution.py`,
  `check_text_boundary.py` and `check_phase9_package_replacement.py`
  from tests/harness with `--compiler MEOC --cc CLANG`. Run
  `check_default_bindings.py --stdlib STDLIB` and
  `check_phase9_fallback.py --compiler MEOC`. The embedded snapshot was
  fresh and all 19 renamed text helpers selected correctly.
- Run `tests/fixtures/package_independence_tests.py` with the same compiler
  and C compiler. Mixed inline and linked providers, private dependencies,
  renamed readiness owners, ordered native inputs, omitted dead helpers,
  C library consumers and rollback passed. The embedded native target test
  and package manifest schema probe also passed.
- Platform package suites were `package_build_tests.py` and
  `standard_package_tests.py` on Windows, `run_linux_package_tests.py`
  on WSL and `run_macos_package_tests.py` on macOS. WSL also passed
  21 native path allocation failures.
- `string_method_tests.py --owned-trim` passed 58 methods and 73
  diagnostics. `run_phase9_compiler_probe.py --run-generated --positive
  tests/fixtures/phase96_build.meo` passed 961 compiler allocation
  failures and resolver-free execution on each host.
- A separate WSL compiler built with Clang `-O1 -g -fno-omit-frame-pointer
  -fsanitize=address,undefined` ran the catalog, package replacement and
  join tests with `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1` and
  `UBSAN_OPTIONS=halt_on_error=1`. No leaks or sanitizer errors were
  reported in those runs.

The Windows graph probe checks tracked allocations, invalid frees, handle
counts, restored native path arrays and a successful build after failures.
The reference rerun used the test sources from commit `7e8137e` and its
retained compiler and library. Counts describe allocation attempts for
the whole probe program, including parsing and native selection.

| Revision | Compiler and package faults | Revision mismatch faults | Handles before and after |
| --- | ---: | ---: | ---: |
| 30 (9.1) | 7388 | 252 | 52 |
| 44 (9.6F) | 13994 | 252 | 52 |
| 45 (9.8) | 14041 | 294 | 52 |

The revision 45 path adds 47 failure positions to the normal revision 44
probe and 42 to the mismatch probe. All tracked storage was released.

### Runtime selection

Use [runtime_selection.py](../../../tests/harness/runtime_selection.py)
with `--compiler MEOC --cc CLANG`. Compare the following revision 45
measurements with the [9.1.7 results](phase-9-baseline.md#917--runtime-selection-and-size-baseline).
Emission uses five warm runs. Compile and link time uses one Clang C99
-O2 build. All four allocation counts match 9.1 on every host. The
minimal C output shrank, while list, case and task C grew. The macOS
list executable grew from 37,432 to 53,976 bytes. Recheck layout in 9.10.

| Host | Case | Attempts | C bytes | Executable bytes | Emit ms | Compile + link ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Windows | minimal | 0 | 167117 | 28672 | 37.36 | 976.66 |
| Windows | list | 11 | 216716 | 49152 | 66.50 | 1252.60 |
| Windows | case | 12 | 344717 | 69632 | 57.23 | 1136.60 |
| Windows | task | 14 | 244667 | 63488 | 64.18 | 1279.32 |
| Linux WSL | minimal | 0 | 167001 | 22240 | 23.99 | 467.91 |
| Linux WSL | list | 11 | 216664 | 36088 | 688.76 | 924.85 |
| Linux WSL | case | 12 | 344673 | 60744 | 767.08 | 897.25 |
| Linux WSL | task | 14 | 244383 | 58632 | 769.42 | 1423.45 |
| macOS | minimal | 0 | 167209 | 35432 | 3.38 | 74.25 |
| macOS | list | 11 | 216424 | 53976 | 8.37 | 137.66 |
| macOS | case | 12 | 344377 | 70616 | 8.11 | 149.87 |
| macOS | task | 14 | 244559 | 57032 | 8.02 | 189.63 |

Windows and WSL shared a machine with allocation testing during these runs.
The WSL compiler and packages were on the Windows mount. For a second
comparison, [profile_catalog.py](../../../tests/harness/profile_catalog.py)
takes `--compilers C30 C44 C45`, copies each complete pair to host-local
temporary storage and alternates CLI order. Every sample requires both
Unicode uppercase symbols only in the case workload and rejects unused
stream support. The table gives median emission time in milliseconds over
six runs after two warmups per pair, in revision order 30 / 44 / 45.

| Host | Minimal | List | Case | Task |
| --- | --- | --- | --- | --- |
| Windows | 31.21 / 31.11 / 32.49 | 42.25 / 52.75 / 54.33 | 44.56 / 53.69 / 54.99 | 41.80 / 54.72 / 52.93 |
| Linux WSL | 1.96 / 1.85 / 1.81 | 6.43 / 12.30 / 12.20 | 6.90 / 12.50 / 12.81 | 6.42 / 11.50 / 11.98 |
| macOS | 2.93 / 2.90 / 2.90 | 5.19 / 7.49 / 7.39 | 5.27 / 7.65 / 7.59 | 5.15 / 7.38 / 7.49 |

Compared with revision 44, each median moved by less than 1.8 ms on
Windows, 0.5 ms on WSL and 0.2 ms on macOS. The three workloads with
imports still take longer to emit than in 9.1. Most of that difference
was already present in revision 44. These samples include process startup
and filesystem work and do not isolate a cause.
