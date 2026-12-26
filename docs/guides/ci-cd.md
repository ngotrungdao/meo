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
| `vscode-lsp-host` | `windows-latest` | Installs VS Code, runs the command-provider test and the real LSP extension-host acceptance, then uploads the VSIX |

Each quick job uploads a short-lived zip artifact whose download contains one
folder:

- `meo-windows-x64/` — `meo.exe`, `stdlib/`, and a trimmed `llvm/` and `mingw/`
  toolchain with Clang, LLD, the runtime DLLs those tools load, and the MinGW
  sysroot;
- `meo-linux-x64/` — `meo`, `stdlib/`, and the bundled `llvm/` Clang/LLD
  toolchain with the C headers and link libraries needed to build a program;
- `meo-macos-arm64/` — `meo`, `stdlib/`, and the bundled `llvm/` Apple Clang
  toolchain with the macOS SDK headers, libraries and frameworks.

After the extension-host checks pass, `vscode-lsp-host` uploads `meo-vscode/`,
which contains the installable `meo-<version>.vsix` built by
`scripts/package_vscode_extension.py`. These CI artifacts expire after one day.

The Windows folder is staged by `scripts/package_windows_toolchain.py`, which
copies the compiler tools and their DLL closure instead of the whole MSYS2
prefix. The extension-host job downloads `meo-windows-x64` instead of
rebuilding the compiler. Windows builds look for Clang beside the compiler,
so the artifact has to include that toolchain. GitHub artifact downloads are
zip files; the uploaded tree is the folder itself. The quick tier already
includes the scripted LSP protocol/navigation tests, the non-network async
runtime smoke and VSIX asset validation. The
real VS Code job additionally checks inline diagnostics, cross-file
definition, typed hover, edits, multi-root projects and compiler-path restart.
Generated grammar, runtime headers and the embedded snapshot are pinned to LF
in `.gitattributes` so Windows checkouts pass the same byte-level freshness
checks as Linux and macOS.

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
  bundled `llvm/` and `mingw/` toolchain;
- `meo-<version>-macos-arm64.tar.gz` — macOS arm64 compiler, `stdlib/`, and
  the bundled `llvm/` Apple Clang toolchain with the macOS SDK;
- `meo-<version>.vsix` — VS Code extension;
- `LICENSE` and `SHA256SUMS`.

The Linux and macOS release jobs stage their host toolchain into `llvm/`,
then run `tests/harness/check_bundled_toolchain.py` with `PATH` emptied and
`MEO_CLANG` unset to prove the archive builds and runs a project from the
bundled compiler. The build jobs also run the distribution check, quick tier,
analysis probes, docs check and (on Windows) the real VS Code extension-host
acceptance before uploading assets. The `publish` job then creates the GitHub
release with generated notes and attaches the files. Re-running the workflow
on the same tag uploads the assets again with `--clobber`.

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
the compiler and host C compiler. The real VS Code acceptance remains
Windows-desktop specific:

```text
python tests/harness/check_meo_vscode_commands.py --compiler dist/meo.exe
python tests/harness/check_meo_lsp_extension_host.py --compiler dist/meo.exe
```

Workflow YAML changes should be reviewed together with these commands; a
local checkout cannot execute GitHub-hosted runner provisioning.
