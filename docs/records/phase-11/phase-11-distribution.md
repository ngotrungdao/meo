# Phase 11.17 — Reproducible distribution

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**Status — complete.**

## Prerequisites and clean builds

The build entry point is `python scripts/build.py`. Python uses only the
standard library; tested interpreters were 3.9.6 (macOS), 3.14.4 (WSL) and
3.15.2 (Windows host).

Platform prerequisites are deliberately not changed:

| Host | Pinned/tested prerequisite |
| --- | --- |
| Windows | Shipped LLVM bundle: Clang 23.1.5 and LLD 23.1.5, plus its MinGW sysroot (`--llvm-root`) |
| WSL/Linux | Clang 21.1.8 with LLD, `-lm`; output must be outside the Windows `dist` directory |
| macOS | Apple Clang 21.0.0, `-lm -liconv`; output must be outside the Windows `dist` directory |

A clean source-only copy (compiler, driver, runtime, scripts, stdlib,
third_party, LICENSE) built successfully on Windows with the existing LLVM
bundle into a separate installation directory. The installed compiler and
its sibling stdlib then built and ran a console program from a working
directory outside the repository. No repository-relative source, stdlib,
runtime header, provider catalog or binding path was needed at runtime.

The driver-regression GitHub workflow provisions the Windows toolchain
explicitly: `msys2/setup-msys2@v2` installs pinned
`mingw-w64-x86_64-clang=23.1.8-1` and
`mingw-w64-x86_64-lld=23.1.8-1` plus GCC libraries, then stages the
`llvm/bin`, `llvm/lib`, MinGW include and library layout consumed by
`scripts/build.py`. The locally tested distribution used LLVM 23.1.5; the
CI pin is a distinct reproducible provisioning choice. Linux, Windows,
macOS and Android workflows verify the distribution manifest after building,
and runtime/driver path filters reflect the top-level directory moves.

## Versioned set

`scripts/distribution.py` computes and verifies
`stdlib/.vo4-distribution.json`. The manifest records:

- format version 1 and `VO4_STDLIB_REVISION` (49);
- compiler file name, byte size and SHA-256;
- SHA-256 and file count of the runtime source tree;
- SHA-256 of the generated embedded snapshot (`embedded_basic.h`);
- SHA-256 of the provider catalog and default binding index;
- SHA-256 and file count of the installed standard library;
- a `set_sha256` over all components, making a mismatched mixed set
  detectable.

`scripts/build.py` writes the manifest into the staged stdlib before
publication, so compiler and library become visible together through the
existing rollback path. `python scripts/distribution.py --verify INSTALL
--source-root SOURCE` checks the installed compiler, library, catalog,
bindings, runtime sources and embedded snapshot; omitting the source root
verifies the installed files alone.

The Windows installation, clean Windows build/install, WSL installation
and macOS installation all verified successfully. Each build's set digest
identifies that build's contents; byte identity of independently rebuilt
compilers is not assumed.

## Dependencies, licenses and size

The distribution contains only project-owned code plus these
redistributables:

| Component | Source / license evidence |
| --- | --- |
| Compiler, driver, runtime, stdlib, provider catalogs and bindings | Project code, Apache-2.0 `LICENSE` |
| tomlc17 | MIT, `third_party/tomlc17/LICENSE`; upstream revision in `third_party/tomlc17/UPSTREAM` |
| Windows LLVM/Clang/LLD | Bundled `dist/llvm`, Apache-2.0 with LLVM exception, `dist/llvm/LICENSE.TXT` |
| MinGW-w64 sysroot/runtime | Bundled `dist/mingw`; component licenses under `dist/mingw/share/licenses/` (binutils, crt, gcc, gettext-runtime, headers, libgcc, libstdc++, libwinpthread, tzdata, winpthreads, zlib, zstd) |

Windows system DLLs are OS-provided and are not redistributed. The Python
interpreter is a build prerequisite, not part of the installed image.

Measured separately on the Windows `dist` installation:

| Measurement | Bytes / files |
| --- | ---: |
| Installed bytes (all files) | 443,294,623 |
| Compressed zip bytes (deflate level 9) | 97,140,587 |
| Files | 3,443 |
| Compiler executable | 1,329,152 |
| Installed standard-library content | 70 files (659,029 bytes including marker/manifest) |
| LLVM bundle | 205,583,357 |
| MinGW sysroot/runtime | 235,723,085 |

No removal is accepted from this inventory: the compiler and stdlib are
required by ordinary clients, tomlc17 by the compiler build, and the bundled
LLVM/MinGW set by native package clients and their tests. The ordinary,
stdlib distribution, native host and package-build checks were exercised
against the complete set; no optional bundled component was identified as
removable.

## Verification

- `scripts/distribution.py --verify .\dist --source-root .`: PASS,
  stdlib revision 49.
- Windows clean source-only build into a separate installation: PASS;
  installed program built and ran (`separate-install-ok`).
- WSL Linux build and installation-manifest verification: PASS.
- macOS build and installation-manifest verification: PASS.
- `tests/harness/stdlib_distribution.py --compiler .\dist\vo4c.exe --cc .\dist\llvm\bin\clang.exe`: PASS,
  including manifest verification, native host checks, package loading and
  rollback.
