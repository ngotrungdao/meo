# Meo 0.1.0 candidate notes

> **Status:** current · **Authority:** release guide · **Owner:** tooling and distribution

This local, unsigned candidate targets standard library revision 65 and
VSIX 0.1.0. Keep it separate from an existing installation.
The compiler reports its development build and library revision. Identify
the snapshot by release.json, the tag commit and SHA256SUMS.

## First project

Extract the matching archive using the [installation guide](installation.md).
Use the absolute path to the new compiler or put its directory first on PATH.

```text
meo --version
meo doctor
meo create cli hello
cd hello
meo check
meo build
meo run -- Meo
meo build --debug
meo debug --adapter-path
```

Continue with [the first hour](developer-workflow.md), the
[language specification](../language/specification.md) and the
[package reference](../language/core-packages.md). For a worked application
try [file search](../../examples/regex_search/README.md) or the
[SQLite and numerical examples](application-validation.md).

## Compatibility review

The [V1 rules](../language/specification.md#which-rule-governs) govern
syntax, checked arithmetic, explicit conversions, value semantics,
ownership, cleanup and unsafe boundaries. The [implementation status](status.md)
records deviations. Keep compiler, generated runtime, standard packages,
default bindings and editor together. Rebuild application code and review
native headers and dependency locks on upgrade. There is no cross-version
binary compatibility promise for generated C, debug sidecars or native handles.

| Standard package group | Public packages |
| --- | --- |
| Text and values | text, bytes, builder, order, format, encoding, math, random, time |
| Host and tools | console, filesystem, paths, process, cli, log, testing, io |
| Data | json, toml, zip, regex, hash |
| Network | address, net, tls, http |
| Interop | native |

Use [standard foundations](standard-foundations.md), [Wave A](wave-a.md),
[Wave B](wave-b.md), [Wave C](wave-c.md), [HTTP](phase-24.md) and
[regular expressions](regex.md) for contracts and limits. A provider's
presence in the catalog does not enable it on every target.
Use [native packages](../language/native-packages.md) for reviewed C
bindings. Keep mutable pointers, allocator state and retained callbacks
behind the package owner.

## Hosts and known issues

* Windows x64 uses the bundled MinGW and LLVM toolchain including
  lldb-dap. A prior Defender quarantine of the 24A services executable
  is unresolved. Keep the Windows live suite and public release blocked.
  Do not disable protections.
* Linux x64 uses the bundled compiler and sysroot. The tested build
  environment is WSL Ubuntu 26.04.1, glibc 2.43, OpenSSL 3.5.5. Install
  a compatible lldb-dap separately for interactive debugging. Older
  glibc releases and other distributions require independent validation.
* macOS arm64 is experimental. Use Xcode 27.2 with SDK 27.2 and host LLDB.
  Configure [native authoring](installation.md#native-authoring-on-macos)
  before running `meo-bind inspect`.
  The stream regression checks the brief delay between group termination
  and waitable child status. Any remaining cleanup warning fails the test.
  Neither macOS Intel nor physical mobile devices are release targets.
* Git is optional for local projects. Install it for Git dependencies.
  Python is needed for source builds and the separate GUI kit launcher.
  The [platform matrix](../architecture/platform-support.md#current-platform-matrix)
  and [GUI checklist](workbench.md#device-and-release-checklist) limit
  deployment claims. Mobile, embedded, alternative backends and full
  upstream Nuklear parity remain outside the desktop release.

## Upgrade and rollback

Save the old archive, VSIX, package lock and a copy of the project.
Verify the new hashes independently. Extract into a fresh directory,
set meo.compilerPath to the new compiler and install the matching VSIX.
Run the example, project tests and debugger before switching PATH.
Use `new http.Client()` for the current host TLS provider. Remove any
old provider argument and review [the migration details](phase-24.md).
If validation fails, restore the previous directory, lock and editor
package as a unit. Avoid mixing native dependencies from different builds.

## Release review and feedback

See [redistribution](redistribution.md), the [source delivery review](release-source-review.md)
and the [verification guide](verification.md).
The [candidate report](release-verification.md) distinguishes the corrected
Windows doctor probe from the earlier verification baseline. Follow its
[offline checks](installation.md#offline-archive-checks) for a clean host.
Record regressions against the commit, archive SHA-256, OS, architecture,
tool versions and library revision. Include a minimal CLI project, expected
and observed output, exit code, first diagnostic and final resource counts.
Remove credentials and private paths before sharing logs. Track the owner,
reproduction status and verified fix in the release log. No public channel
or public release has been opened.
