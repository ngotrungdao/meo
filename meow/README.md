# Meow application toolkit

> **Status:** experimental toolkit · **Authority:** implementation · **Owner:** Meow maintainers

See [Phase 48 adoption](plans/phase-48-adoption.md) before switching compiler seeds or migrating application data.

Meow is a separate executable written in Meo. Its application commands live in
`src/`; TOML catalogues supply commands, templates and target profiles. The small
`host/` native package supplies filesystem/process primitives, cache locks and host identity. Meo's C compiler,
runtime, package planner, atomic build publication, LSP and DAP remain independent.
Non-stdlib packages and application examples live in `packages/` and `applications/`.
Meo retains `stdlib/`; the CLI uses only its declared dependencies.

Meow's [outlook](plans/outlook.md) defines an application framework for CLI,
Nuklear desktop/mobile and REST server applications, with microcontrollers later.
AI experiments remain ordinary CLI applications outside the framework package
tree. Game-engine development belongs to outside developers.

## Installed Meow

Extract the complete platform ZIP into a folder such as `C:\meow` or
`/opt/meow` and add that folder to PATH. The four executables share this
directory. The framework assets and `bootstrap/compiler-pin.json` are
installed alongside `meow`.
Use `meow create cli hello`, then `cd hello`, `meow build` and `meow run`.
Meow verifies the compiler, stdlib and pinned tools in the distribution
directly. No bootstrap, private compiler copy or environment settings are
needed. `meow doctor` shows the compiler path. Replace the whole installation
to upgrade or roll back. The compiler cache below is for source development.

## Product navigation

- [Documentation index](docs/README.md)
- [Roadmap](docs/roadmap.md)
- [Product outlook](plans/outlook.md)
- [Plans](plans/README.md)
- [Application packages](packages)
- [Application examples](applications)
- [Tests and verification](tests/README.md)
- [Meo language handbook](../docs/README.md)

## Build with a host-qualified compiler pin

From the repository root, first build Meo and stage its matching host
toolchain. Generate a temporary pin from those exact compiler, stdlib and
toolchain files, then pass it to the coordinator:

```text
python meow/scripts/meow_pin.py --compiler-directory dist --host windows-x64 --toolchain-root dist --output meow/build/compiler-pin.json
python meow/bootstrap/build.py --compiler dist/meo.exe --toolchain-root dist --pin meow/build/compiler-pin.json
```

For Linux or macOS, use that host name and pass the staged Clang wrapper with
`--clang <install>/llvm/bin/clang`; pass the resulting pin to `build.py` the
same way. The coordinator verifies the compiler, complete stdlib and selected
toolchain files, builds Meow, installs the seed through Meow, runs doctor, and
rebuilds Meow using its cached compiler. It writes a development receipt under
ignored `meow/build/`. Release workflows generate the platform pin from their
qualified build and put it beside the packaged Meow executable.

For source development, set `MEO_TOOLCHAIN_ROOT` to the absolute installed toolchain directory on Windows;
set `MEO_CLANG` to the pinned absolute Clang executable on Linux. These tools stay
outside compiler seed copies. Compiler/stdlib and listed tool hashes are checked
before delegation. This development pin is input identity, not publisher
authentication or release approval; the full SDK/sysroot is not attested.

`MEOW_HOME` selects this directory (otherwise discovered beside the executable).
Use `meow/build/meow.exe` on Windows or `meow/build/meow` on Linux:

```text
meow --help
meow commands --json
meow bootstrap status
meow doctor
meow create cli hello
```

Inside `hello`, run `meow check`, `meow build`, and `meow run -- <arguments>`.
`create package` makes a source package; its build currently checks the source.
`meow package` delegates acquisition, locks and caching to the
[shared Meo package tool](../tools/packages/README.md), using the same arguments
as `meo package`.
`create c-library` makes a C ABI library, built through the existing Meo library
pipeline. Real C and C++ consumers are exercised by the project regression.
Public projects use `meow.toml`; owned `.meow/backend` projects delegate compilation
to Meo. Existing Meo CLI projects can also be built/run through Meow.

A C-library project may set `artifact = "c-source"` in `[project]` to select
Meo's generic source artifact. `meow build --debug` delegates that selection to
the shared builder and produces C, public declarations and a compiler debug map.
The initial artifact requires self-contained sources; native provider closure
and complete mobile app recipes remain work in progress.

## Compiler refresh and cleanup

The only selected compiler is `bootstrap/compiler-pin.json`. Changes to declared
Meo compiler/runtime/driver/stdlib inputs make the quick-tier freshness check
fail. Build and qualify that candidate on each affected host, record its exact
bundle using `meow/scripts/meow_pin.py --compiler-directory ... --host ... --output ...`,
review the host record and refresh the pin. A failed qualification keeps the old
pin; changing language sources never silently promotes an untested binary.

Default caches are `%LOCALAPPDATA%/Meow/bootstrap/windows-x64` and
`$XDG_CACHE_HOME/meow/bootstrap/linux-x64` (fallback
`$HOME/.cache/meow/bootstrap/linux-x64`). Experimental macOS uses the same
XDG/HOME rules under `meow/bootstrap/macos-arm64`. `MEOW_CACHE` selects an explicit
cache. Normal operations hold shared read leases; bootstrap updates require an
exclusive lease and reject an in-use compiler. Retention is one active compiler,
at most one rollback and one temporary owned stage. Each retained bundle includes
its pin snapshot. Promotion journals support recovery; owned orphan stages and
superseded seeds are removed. Verification rejects extra stdlib/cache files as
well as changed pinned bytes. Retirement uses the same verifier with the retained
seed receipt; unknown files block promotion and are preserved.
No compiler installation is retained in the system temporary directory.

Cache and project destinations require atomic directory rename without replacing
an existing destination. WSL's mounted Windows filesystem (DrvFS) rejected that
operation with host error 22 in qualification; use the native Linux filesystem
for Linux caches and created projects. Meow reports the host code and fails
without substituting a weaker publication operation. Linux tests use owned native
temporary trees and remove their test compiler copies when the suite exits.

## Data-driven extensions

`catalogue/commands.toml`, `templates.toml` and `targets.toml` own the installed
metadata. `MEOW_COMMANDS`, `MEOW_TEMPLATES` and `MEOW_TARGETS` explicitly select
extra/local metadata. External commands require a namespace, an explicit absolute
provider executable, and typed flag/string/integer/enum options. Providers run
without a shell. `MEOW_NO_EXTENSIONS=1` disables extra commands. Discovery and
command help do not run providers or require an installed compiler. The regression
adds a nested command, template and target without rebuilding either executable.

## SDKs, apps and interactive sessions

Meow registers explicitly selected local SDK adapters; it never downloads or
repairs an SDK during create/build/editor startup:

```text
meow sdk register android <sdk-root> meow/adapters/android.toml
meow sdk verify android
meow devices --provider android --json
meow app logs --provider android --device <serial>
```

`adapters/ios-simulator.toml` pins Apple's installed `simctl` executable under the selected Xcode Developer root.
Registration pins the descriptor and declared tool bytes. Host tool paths,
operations, exact argv, child environment and parameter constraints live in TOML.
Declared custom parameters use repeated `--set name=value`. Unsupported operations
fail explicitly. One-shot responses are bounded JSON; streamed operations inherit
binary stdin/stdout/stderr, backpressure and cancellation without a shell. Stream
commands reject `--json` explicitly.
Hardware and SDK availability remain separate from adapter fixture acceptance.

An operation may use `steps = [{argv = [...]}, ...]` instead of `argv`.
Meow preflights all steps before starting provider actions, permits at most
32 steps and runs them in order with the same provider lease and child
environment. The first failed step stops execution; JSON reports `completedSteps`.
Only the final step may stream, and captured workflow output is bounded to
1 MiB. Bundling publishes only after every step succeeds. `meow app deploy`
uses the adapter's install-and-launch recipe; it requires an explicitly selected
artifact, application identity and device. This does not yet supply a mobile
project build or remote debugging workflow.

To create a desktop Nuklear app, prepare an SDK with the existing package author
recipe, then record it with `meow/scripts/meow_gui_sdk.py --root <sdk> --host <host>`.
Register its generated descriptor as `gui`, then use `meow create app counter`.
This copies qualified SDK inputs into the new project using the Meow-owned
packages. The project content lock projects into Meo's generic verified-input
manifest. Builds, debugging and live LSP queries reject changed protected inputs,
including unsaved protected source overlays. Application source remains editable
unless explicitly listed in that lock.

`meow bundle --provider <id>` builds through Meo before invoking the adapter's
package operation. An owned staged file commits to a hash-addressed active/rollback
artifact store only after success; failure preserves the previous package. A
Meow project lease spans build through packaging/publication, preventing another
Meow build from replacing that input. SDK readers remain concurrent, while SDK
removal/requalification requires an exclusive provider lease.
Runtime sidecars and project environment are declared in project metadata.
Original source/native directories and debugger cwd are passed to the shared Meo
pipeline; no copied source tree or second semantic/build/debug implementation exists.

## VS Code and verification

Both tools use PATH by default. For source builds, set `meow.executablePath` independently of `meo.compilerPath`. Meow projects route
build/run/test/debug and LSP through Meow to its verified compiler. The extension
uses Meow command discovery for its toolkit picker, retains Meo's language server
and DAP, and watches both project manifests and locks. SDK component files belong
to their containing Meow application when resolving editor commands.

Run the focused suites sequentially:

```text
python meow/tests/meow_tests.py --compiler <meo>
python meow/tests/memory_tests.py --compiler <meo>
python meow/tests/sessions_tests.py --compiler <meo> --installed-editor
python meow/tests/gui_tests.py --compiler <meo> --sdk <prepared-sdk>
```

These cover real created projects, Unicode paths/arguments, failed publication,
C/C++ consumers, extensions, pin rollback/recovery, managed/native cleanup,
binary interactive transport, SDK packaging, original-source LSP/DAP and an
isolated installed VSIX. GUI and real-device prerequisites are explicit.
SDK acquisition, mobile application toolchain qualification, embedded runtime
ports, clean-host and release approval remain separate gates. The broader
[Phase 44 gates](../plans/phase-44.md) remain open until their evidence exists.
