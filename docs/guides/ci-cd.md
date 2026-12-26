# CI/CD and releases

> **Status:** current · **Authority:** repository automation procedure · **Owner:** repository automation

The repository uses GitHub Actions for continuous integration and tag-driven
release assets. Workflow definitions are the source of truth:

- [ci.yml](../../.github/workflows/ci.yml) — pull requests, pushes to `main` and
  manual runs;
- [release.yml](../../.github/workflows/release.yml) — version tag pushes.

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
The verifier also checks the source notices, installed standard library,
toolchain files and Windows LLDB pins. Each native run uses a fresh tree
outside the checkout. The CLI smoke removes developer tools from PATH,
checks failure diagnostics and compares the previous executable, debug
binary and source map byte for byte. The editor tests use clean profiles.
See the [local commands](installation.md#tests).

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

- `meo-<version>-linux-x64.tar.gz` — Linux x64 compiler, `stdlib/`, and the
  bundled `llvm/` Clang/LLD toolchain with its include/library sysroot;
- `meo-<version>-windows-x64.zip` — Windows x64 compiler, `stdlib/`, and the
  bundled `llvm/` and `mingw/` toolchain including LLDB DAP and notices;
- `meo-<version>-macos-arm64.tar.gz` — macOS arm64 compiler, `stdlib/`, and
  the bundled `llvm/` Apple Clang toolchain with the macOS SDK;
- `meo-<version>.vsix` — VS Code extension;
- `artifacts.json`, `LICENSE` and `SHA256SUMS`.

Linux and macOS also run `tests/harness/check_bundled_toolchain.py` on the
staged toolchain. Both CI and release use `scripts/release_archive.py` and
run the same installed workflow. Publication waits for all three hosts,
downloads the four original files and runs `scripts/check_release.py --assets`
before generating checksums. The report includes the tagged revision, sizes,
versions and hashes. Re-running a tag uses `--clobber` on GitHub.

The release workflow publishes only GitHub release assets. It does not publish
to the Visual Studio Marketplace, code-sign binaries or create installers.
All three host archives contain the native toolchain required by the current
self-contained installation contract. The Windows archive uses the same
trimmed Clang/LLD/MinGW layout as the CI artifact. The Linux bundle targets Ubuntu-like x86_64 glibc hosts and its
generated programs still use the host dynamic loader; the macOS bundle
contains Apple's Xcode Clang and macOS SDK from the runner, so review the
applicable Xcode/SDK redistribution terms before publishing a public release.

## Local checks before opening a PR

The workflows call the same scripts used locally. A minimal pre-PR check is:

```text
python scripts/build.py
python scripts/distribution.py --verify dist --source-root .
python tests/harness/run_quick.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python tests/harness/phase11_context.py --save C:\temp\meo-analysis --llvm-root dist
python scripts/check_docs.py
python scripts/check_release.py --tag v0.1.0
```

On a Unix host use the current [installation guide](installation.md) paths for
the compiler and host C compiler. To reproduce the packaged checks locally,
start with a full installation and a fresh output directory. Use the same
VSIX on all three machines.

```text
python scripts/release_archive.py --install dist --output release
python scripts/package_vscode_extension.py --output release/meo-0.1.0.vsix
```

Run the [candidate checks](installation.md#tests) against each matching host.
After collecting all four outputs, run
`python scripts/check_release.py --tag v0.1.0 --assets release`.

Workflow YAML changes should be reviewed together with these commands; a
local checkout cannot execute GitHub-hosted runner provisioning.
