# Release workflow and verification

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

The repository uses GitHub Actions for continuous integration and tag-driven
release assets. Workflow definitions are the source of truth:

- [ci.yml](../../.github/workflows/ci.yml) — pull requests, pushes to `main` and
  manual runs;
- [release.yml](../../.github/workflows/release.yml) — version tag pushes.

## Handbook links after the reorganization

Use the [topic index](../README.md) as the handbook entry point. Replace
older installation links with [installation](../getting-started/installation.md)
and former syntax or specification links with [language topics](../language/README.md).
The [support matrix](platforms.md) replaces the architecture directory's
platform page. Preserve versioned copies of earlier releases. No external
redirects are installed by the local site generator.

## Continuous integration

`CI` runs on `pull_request` and `push` to `main`, with `workflow_dispatch` for
manual runs. A new push to the same ref cancels the older run.

| Job | Runner | Checks |
| --- | --- | --- |
| `quick-linux` | `ubuntu-latest` | Build, distribution verification, quick tier, analysis probes, docs, bundled Clang artifact |
| `quick-windows` | `windows-latest` | Pinned MSYS2 Clang/LLD build, distribution verification, quick tier, analysis probes, docs, compiler artifact |
| `quick-macos` | `macos-15` (arm64) | Apple Clang build, distribution verification, quick tier, analysis probes, docs, bundled Clang artifact |
| `installed` | Windows, Linux and experimental macOS, one at a time | Verify clean extraction, rollback, LSP and native DAP, then both installed VS Code suites |

The quick jobs upload the versioned archives listed below. Linux also builds
one `meo-vscode` artifact. Windows checks the command provider with Node.
These CI artifacts expire after one day. The shared
[installed workflow](../../.github/workflows/candidate.yml) downloads the
host archive and that same VSIX in each job. The engine and editor checks
have separate step results. A missing debugger or editor fails its step. The CI jobs require native
Undo. The optional locked-Mac check is only for a local run with an
explicitly recorded exclusion.

Each archive includes `release.json` with the host, version, compiler and
library set digest and a digest covering every payload file and link.
Each Meow bundle carries a host-qualified pin generated from that archive's
compiler, standard library and selected Clang toolchain. The installed Meow
bootstrap cache therefore matches the compiler shipped beside it.
The verifier also checks the source notices, installed standard library,
toolchain files and Windows LLDB pins. Each native run uses a fresh tree
outside the checkout. The CLI smoke removes developer tools from PATH,
checks failure diagnostics and compares the previous executable, debug
binary and source map byte for byte. The editor tests use clean profiles.
See the [local commands](verification.md#tests).

Deep host/package regressions (`Driver regressions`,
`macOS Clang regression`, `Android feasibility`) remain explicit
`workflow_dispatch` workflows. They are not run on every pull request because
they provision larger toolchains, emulators or physical-host prerequisites.

## Releases

Create a release by pushing a tag whose name is `v` followed by the version
in [editors/vscode/package.json](../../editors/vscode/package.json):

```text
git tag -a v0.1.0 -m "Meo 0.1.0"
git push origin main --tags
```

`scripts/check_release.py --tag <tag>` fails in every build job if the tag and
VSIX version do not match.

The `Release` workflow builds and verifies all three host platforms, packages:

- `meow-<version>-linux-x64.zip` — Linux x64 Meo, Meow and shared package
  command, `stdlib/`, and the bundled Clang/LLD/LLDB toolchain with its
  include/library sysroot;
- `meow-<version>-windows-x64.zip` — Windows x64 Meo, Meow and shared package
  command, `stdlib/`, and the bundled Clang/LLD/LLDB and MinGW toolchain;
- `meow-<version>-macos-arm64.zip` — macOS arm64 Meo, Meow and shared package
  command, `stdlib/`, and bundled open-source Clang/LLD/LLDB tools;
- `meo-<version>.vsix` — VS Code extension;
- `artifacts.json`, `LICENSE` and `SHA256SUMS`.

The ZIP root contains `meo`, `meow`, `meo-package` and `meo-bind`, with
`.exe` suffixes on Windows. The installed workflow extracts each ZIP and
checks all four by command name from outside the installation with one
added PATH directory. Meow reads `bootstrap/compiler-pin.json` beside its
assets and verifies the sibling compiler. The repository keeps its separate
`meow/` source tree.

Linux and macOS also run `tests/distribution/release/check_bundled_toolchain.py` on the
staged toolchain. Both CI and release use `scripts/release_archive.py` and
run the same installed workflow. Publication waits for all three hosts,
downloads the four original files and runs `scripts/check_release.py --assets`
before generating checksums. The report includes the tagged revision, sizes,
versions and hashes. Re-running a tag uses `--clobber` on GitHub.

The release workflow publishes only GitHub release assets. It does not publish
to the Visual Studio Marketplace, code-sign binaries or create installers.
The macOS archive excludes Apple's SDK and debugserver. Building and debugging
there requires Xcode Command Line Tools; its wrapper selects the host SDK with
`xcrun`, and LLDB uses Apple's system debugserver. This keeps the archive
within Apple's redistribution terms while bundling the open-source LLVM tools.
Linux targets Ubuntu-like x86_64 glibc hosts; generated programs still use the
host dynamic loader. The VSIX is built in the Linux job.

## Local checks before opening a PR

The workflows call the same scripts used locally. A minimal pre-PR check is:

```text
python scripts/build.py
python scripts/distribution.py --verify dist --source-root .
python tests/run.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python tests/compiler/analysis/frontend_context.py --save C:\temp\meo-analysis --llvm-root dist
python scripts/check_docs.py
python scripts/check_release.py --tag v0.1.0
```

On a Unix host use the current [installation guide](../getting-started/installation.md) paths for
the compiler and host C compiler. To reproduce the packaged checks locally,
start with a full installation and a fresh output directory. Use the same
VSIX on all three machines.

```text
python scripts/release_archive.py --install dist --output release
python scripts/package_vscode_extension.py --output release/meo-0.1.0.vsix
```

Run the [candidate checks](verification.md#tests) against each matching host.
After collecting all four outputs, run
`python scripts/check_release.py --tag v0.1.0 --assets release`.

Workflow YAML changes should be reviewed together with these commands; a
local checkout cannot execute GitHub-hosted runner provisioning.

## Installation matrix

| Host tested | Download bytes | Extracted bytes | Compiler, debugger and TLS |
| --- | ---: | ---: | --- |
| Windows x64 10.0.26300.0 | 118,987,428 | 545,101,793 | MSYS2 MinGW64 Clang, LLD and LLDB 23.1.8-2. System Schannel 10.0.26100.1. Live TLS blocked. |
| WSL Ubuntu 26.04.1 x64 | 93,843,140 | 316,469,369 | Clang and LLD 21.1.8, GCC 15 support, glibc 2.43. Separate LLDB DAP 21.1.8 and OpenSSL 3.5.5. |
| Experimental macOS 27.2.1 arm64 (26B131) | 2,595,410 | 6,244,632 | Host Xcode 27.2 (27B52), Apple Clang 21.0.0, SDK 27.2, LLDB 2103.0.34.407, Network.framework and Security. |

Extracted bytes sum regular file lengths. Filesystem allocation, SDKs,
external tools and project outputs cost extra. Windows includes the full
debugger profile. Linux stages the libc and kernel development headers
by package, avoiding unrelated SDKs under `/usr/include`. The linker and
compiler use bundled dependencies apart from the loader, libc and libm.
The Linux compiler launcher requires `/bin/sh`. Older glibc, other
distributions, macOS Intel, physical devices and mobile releases were
outside this matrix.

The earlier local Mac candidate used Xcode directly. That archived
qualification record describes the previous packaging design. Native inspection rejected a
missing installation-local Clang, then rejected a linked SDK outside the
review boundary. Staging Xcode locally preserved containment and passed
constant discovery, verification and project consumption. Reconfiguration
refused to replace the previous tools. Do not redistribute that local copy.

## Acceptance and recovery

The [archive gate](../../tests/distribution/release/check_release_candidate.py) extracted
each archive to a new path, checked installed native headers and prebuilt
code, created a CLI project, and ran check, build, run, test and debug
builds. Rejected edits preserved the release image, debug image and sidecar.
Removing a package tree produced an error. Restoration, relocation and
switching back succeeded. No candidate processes remained in the shutdown
check. Windows used System32 and Linux an empty PATH for project execution.
The [standalone checks](../getting-started/installation.md#offline-archive-checks) added a
Windows project with only system tools on PATH and a Linux project in a
new filesystem with only the release, shell, loader, libc and libm.
The Linux project had no network access, Git, Python, host compiler or curl.
Both checks built a release and debug executable, forwarded a spaced
argument and preserved the last executable after source rejection.
The Mac ran a project with a clean environment and home using host Xcode.
A pristine Windows installation remains pending.
Those clean-host checks used local dependencies and reviewed offline snapshots.
Current [Git source acquisition](../tooling/dependencies.md#git-source-packages)
uses a separate shared tool; the existing clean-host evidence does not qualify
that tool or its distribution. Prepared builds still require no implicit Git
fetch.

The original Windows doctor probe required a target-prefixed header
although the staged MinGW uses `mingw/include/stdio.h`. The corrected
driver checks both layouts. A negative fixture confirmed that the check fails
when both headers are absent. The standalone check rejected
an incorrect hash before extraction. The Windows PowerShell policy
rejected the unsigned script. The workspace PowerShell permitted the
local file without a policy change.

The corrected tag passed the quick tier, distribution check, extracted
installation and both VS Code 1.151.1 extension-host suites on all three
hosts. Tests installed the same VSIX in private profiles. Linux used
the native x64 build. Formatting Undo timed out once under WSLg after
passing on the baseline. Both suites passed with unchanged assertions
under Xvfb. The cause of the WSLg timeout remains unconfirmed.
macOS ran the arm64 build. Native Undo
passed on Windows and Linux. On the locked Mac the first formatting
Undo timed out. Locked-session mode verified edits and restoration for
formatting, an import fix and three renames. Native Undo remains unverified
there. The debugger stopped on Meo source and exercised suspended tasks,
Test Explorer cancellation, reruns and debug on each host.

The preceding candidate at `34cb89c6be0e4fa0f90787b95107dcf6797a52a1`
provided the wider regression baseline. The correction covers the Windows
doctor probe. Standard packages, runtime, ownership, language
rules and VSIX sources are unchanged. It passed 14 package projects per host, 640
regex comparisons in each build mode, offline HTTP checks, file search,
LSP and the 11 native LLDB engine checks including Test Explorer.
The Windows upgrade check switched a CLI project from the preceding
development installation to the candidate and back. A rejected build
preserved the previously runnable program. No older published release
was available. Git versions were 2.56.1.windows.1, 2.53.0 and Apple
Git 2.54.0 respectively.

These application checks sampled the Phase 26 workflows. They exclude full GUI, mobile,
stress and Phase 10.10 reruns. Generated binding tools produced unused
expression warnings. Apple Clang also warned about the deprecated
posix_spawn_file_actions_addchdir_np function.

## Memory and performance

The following measurements and fault sweeps belong to the preceding
candidate. They were not repeated for the doctor correction.

| Check | Windows | WSL | Mac |
| --- | ---: | ---: | ---: |
| Literal workload median ms | 7.710 | 1.221 | 3.280 |
| Regex workload median ms | 8.896 | 1.967 | 4.102 |
| WebSocket decode median ms | 63 | 72 | 24 |
| Main network audit, transport handles closed/opened | blocked | 19/19 | 19/19 |
| Provider references released/acquired | blocked | 21/21 | 201/201 |
| Worker calls completed/started | blocked | 98/98 | 95/95 |
| Borrowed bytes returned/borrowed | blocked | 545680/545680 | 496528/496528 |

These medians use three runs with the same [25A](../../tests/stdlib/regex/regex_memory.py)
and [24A](../../tests/stdlib/network/loopback_tests.py) workloads. Regex includes
startup for 32 iterations. The mask workload decodes sixteen 65,535-byte
frames. Compare the [optimized allocation baseline](../roadmap.md#open-work-and-approval-gates)
and [24A measurements](../roadmap.md#open-work-and-approval-gates).
Linux and Mac mask medians compare with 75 and 24 ms respectively
in 24A. Service replay took 534.1 and 303.4 ms in single observations.
These observations do not establish a throughput guarantee.
Each host denied all 502 observed regex allocation sites once and
persistently, then passed a retry. All 1,004 denials per host ended at
zero tracked allocations and bytes. The regex workload stayed at 1,265
attempts and 5,480 peak tracked bytes. The file search project checked
interrupt, timeout, 38 sampled failure sites and retry.

The [stream check](../../tests/stdlib/packages/installed_packages_tests.py) now rejects child
cleanup diagnostics even if a subprocess returns success and zero bytes.
On a pre-fix Mac build it reproduced group termination error 1. A temporary
diagnostic build saw 75 exits become waitable on the first delayed check.
Darwin now allows up to four one-millisecond pauses on group EPERM within
the existing reap budget. The leader stays reserved until consumed.
A missing exit confirmation still reports the error. The stream
fixture exercised 243 sites in both failure modes per host. The ordinary
and sanitized Mac runs finished without the warning. No matching Mac
test child remained at inspection.

Only bounded loopback ran on Linux and Mac. The success, rejected upgrade,
fault, cancellation and recovery cases covered HTTP, HTTPS and WebSocket.
The primary audits released all 19 owners on each host. Additional REST
cases exercised connection reuse, an interrupted upload, deadline, failed
allocation and retry with zero tracked bytes. Linux also ran HTTP, HTTPS
and frames in a minimal filesystem without libcurl. The Mac control loaded
the same Apple system curl image as Network.framework. There is no direct
curl dependency or selectable legacy provider.

Selected POSIX ledger probes used ASan and UBSan. Leak detection was enabled
on Linux and disabled on macOS. ASan warns that context switching has
limited support. The new counters cover resources acquired by Meo adapters,
including OpenSSL contexts and sessions or Network and dispatch references.
They cannot measure private allocations or caches inside OS providers.
The Windows adapter tracks socket attempts and Schannel resources, but its
live counts remain unverified.

## Release decision

Keep public distribution blocked. The previous 24A Windows services
quarantine has no clearance. Leave protections enabled. The [source companion](release-notices.md)
was verified against the corrected archives. Recheck external delivery
before any future publication. No publisher credentials were used.
Windows tools have no Authenticode signature. The Mac executables have
linker ad hoc signatures only. There is no Developer ID, notarization,
detached release signature or signed checksum file. Checksum verification
detects corruption but cannot authenticate the publisher.

See the [candidate guide](../status.md) for migration and reporting.
Track any regression against the archive digest and isolated commit.
Publication and external feedback remain deferred.

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
