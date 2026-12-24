# Phase 9 reference builds

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## 9.1.1 — Compiler and standard library pairs

**Verified on Windows x64, Linux x64 under WSL2 and macOS arm64.**

Use commit `7e8137e31d3fc598de9624d4a0d1778e85477a6c` with stdlib
revision **30** for the [Phase 9 comparisons](../../history/legacy-roadmap.md#91--establish-the-phase-9-baseline).
All three builds passed the embedded snapshot check in `scripts/build.py`.
All seven manifests declare revision 30. The 38 installed package files
match the pinned sources byte for byte on each host.

### Retained installations

| Host | Reference compiler | Bytes | SHA-256 of executable |
| --- | --- | ---: | --- |
| Windows | `tiny/phase9/9.1.1-7e8137e/windows/vo4c.exe` | 1,465,344 | `a3dab0cb8ddf60e4715a9766bbd41351def446f2461f9d46802f098bdf3bd957` |
| WSL | `tiny/phase9/9.1.1-7e8137e/linux/vo4c` | 1,325,592 | `cb193b76bd1b4054a6172f246d998b0d2996458547c2905c8653cc8314060215` |
| macOS | `~/vo4-baselines/9.1.1-7e8137e/macos/vo4c` | 1,351,720 | `91979bb6cab3f239fb0bdfb5a867c1d6a81efffcad7e2688c256aa0d17f4638d` |

Windows and WSL paths start at the repository root. The Mac path is on
the configured test host. These are local artifacts outside version control.
Keep them out of scratch cleanup. For comparison or rollback, select the
listed compiler directly or copy its **entire containing directory** into a
fresh location. Keep the sibling `stdlib` and the Windows `llvm` and `mingw`
directories together. Build candidates elsewhere.

Each parent directory contains `source/`, `inputs.sha256`, a
`<host>-pair.sha256` manifest and `smoke-<host>/`. The Windows and WSL
parent also retains `inputs.tar` and `windows-tools.sha256`. Verify the
manifest digest below, then verify its files from the appropriate directory.
For example, from the WSL repository root run

```sh
cd tiny/phase9/9.1.1-7e8137e/linux
sha256sum -c ../linux-pair.sha256
```

Use `shasum -a 256 -c ../macos-pair.sha256` from the Mac pair directory.
From the Windows pair directory use the same WSL command with
`../windows-pair.sha256` and `../windows-tools.sha256`.

### Build provenance

The Windows and WSL builds used one Git archive. Every extracted file was
checked against the corresponding Git blob ID before accepting the baseline.
To recreate the input tree from the repository in an empty workspace, use

```sh
git -c core.autocrlf=false archive --format=tar --output=inputs.tar 7e8137e31d3fc598de9624d4a0d1778e85477a6c compiler scripts stdlib third_party
mkdir source
tar -xf inputs.tar -C source
```

The Mac build used a clean directory populated from sources already on
that host. After CRLF to LF conversion, its 247 files matched the corresponding
Git archive subset by SHA-256 before compilation. The only exclusions were
`driver_linux_backend.c`, `native_linux_link.c`, `unit_arguments.h`,
the Windows `clang_backend.c`, and tomlc17's `LICENSE` and `UPSTREAM`.
None are inputs to the Mac build. All Mac translation units, included project
headers, build scripts and packaged files were present. A fresh build can
use the full pinned archive on all hosts.

| Host | Toolchain | Compiler build flags in the pinned script |
| --- | --- | --- |
| Windows 11 build 26300 | Python 3.15.2, Clang and LLD 23.1.5, bundled MinGW UCRT64 | `--no-default-config --target=x86_64-w64-windows-gnu --sysroot=<bundle>/mingw --ld-path=<bundle>/llvm/bin/ld.lld.exe -rtlib=libgcc -static -std=c99 -Wall -Wl,--dynamicbase`, link `-lshell32 -ladvapi32 -lntdll` |
| WSL2 kernel 6.18.58.1, glibc 2.43 | Python 3.14.4, Ubuntu Clang 21.1.8 (6ubuntu1), LLD 21.1.8 | `-fuse-ld=lld -std=c99 -Wall`, link `-lm` |
| macOS 27.2.1 (26B131) | Python 3.9.6, Apple Clang 21.0.0 (clang-2100.4.1.1), ld-27106.1, SDK 27.2 | `-std=c99 -Wall`, link `-lm -liconv` |

The script supplies the translation units and includes `compiler/include`,
`compiler/src`, `runtime` and `third_party/tomlc17`. No optimization
or sanitizer flags were added. Equivalent commands below assume the extracted
`source/` directory and fresh output paths. Replace `BUNDLE` with the original
Windows distribution root containing LLVM and MinGW.

```sh
# Windows
python source/scripts/build.py --llvm-root BUNDLE --output-dir windows
# Linux WSL
mkdir linux
python3 source/scripts/build.py --clang /usr/bin/clang --output linux/vo4c
# macOS
mkdir macos
python3 source/scripts/build.py --clang /usr/bin/clang --output macos/vo4c
```

### Checksums

Each manifest line is a lowercase SHA-256 digest, two spaces, a relative
path with forward slashes and a single LF. Input paths are sorted by name
relative to `source/`. The stdlib digest covers just the 38 `stdlib/` lines.
Pair manifests list the executable, generated `stdlib/.vo4-stdlib` marker
and those 38 files in that order. The marker uses host line endings.
The tools manifest covers the two bundled tool directories and
`MINGW-PACKAGES.txt`. These hashes identify the retained files. Rebuilding
with different paths, timestamps or system SDKs may change executable hashes.

| Input or manifest | SHA-256 |
| --- | --- |
| Windows and WSL `inputs.sha256` (253 files) | `6747c42810eb72bbe3303c1ac22d3db93bd5b4760a712cee9c31805b4ca3ee33` |
| Mac `inputs.sha256` (247 files) | `17e4e92a5f5625f337ab32845d85497f2bea3ebf0c289867039b3749747f419d` |
| Shared stdlib file list | `60a21758ee19d9156a22e5386c96d8b4441d15b3709412e46bef4dfa52d8cdb4` |
| `windows-pair.sha256` | `f534a8b9f6c47588f27237b2ef84d925e5d890bd6af59b27f2f7851932cf3e6e` |
| `linux-pair.sha256` | `31b0719ad7cb3d0cf42c336cb2af12a5dc5bf8cae59852ef7d1c761b0013c802` |
| `macos-pair.sha256` | `0a4ae8c978d6de0bb186bc17730f5c9d7edd6071afd0154d1a912f44659fc207` |
| `windows-tools.sha256` (3,371 files) | `fba5e4fe13b74d88aa636f469eb026acb120995d094d8a53c2751a5e9ba1c801` |
| WSL `/usr/bin/clang` | `412bbe8c60571a1eb06f48fde89635033621caeb01a9b4ee76d46711bae8e932` |
| WSL `/usr/lib/llvm-21/bin/ld.lld` | `6a65863a9eba1af6b6e8969f8e96a5ad4df0e8b705f98491a28b1790ce35718c` |
| Mac Clang selected by `xcrun` | `fc5e3cbba6ad54059295cad716aacb05ace8235f5f7a6031f1d8c15d24bd6d66` |
| Mac ld selected by `xcrun` | `7f7041b1bb30e5e6a815a55edf374065d5c82e1ab93f84d5b6ed5656ded24bcf` |

### Smoke verification

Each retained compiler built the following `main.vo4` with its default
executable build command, `vo4c main.vo4`. WSL and macOS used
`VO4_CLANG=/usr/bin/clang`. The source uses LF after both lines.

```vo4
import std.console { print };
void main() { print(" 42 ".trim().parseInt64()); }
```

All three programs exited with status 0 and printed `42` followed by the
host newline. This checks installed package resolution, string helpers,
C compilation, linking and execution. The expanded method matrix, removal
experiments and performance comparisons are tracked separately in 9.1.2–9.1.8.

## 9.1.7 — Runtime selection and size baseline

The [runtime selection harness](../../../tests/harness/runtime_selection.py) passed
its dependency-selection checks, selective native package checks, Unicode
probe, four compiled benchmark programs and runtime allocation probes on all
three hosts using the 9.1.1 compiler pairs. Run it with
`--compiler <reference> --cc <clang> --save-c <output-directory>`.
The four emitted C files for each host are retained under
`tiny/phase9/9.1.7/{windows,linux,macos}/`. The Mac originals are also under
`~/vo4-baselines/9.1.7-7e8137e/macos/`.

Emission is the median of runs two through six, in milliseconds. Compile/link
time is one `clang -std=c99 -O2` build, in milliseconds. Allocation attempts
come from a separate build of the same generated C with
`VO4_RUNTIME_VALIDATE` and `VO4_COUNT_ATTEMPTS`; they are excluded from
both timing windows. C and executable sizes are bytes. These are measurements
of the retained reference, not cross-host speed rankings.

| Host | Case | Allocation attempts | C bytes | Executable bytes | Emission ms | Compile/link ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Windows | minimal | 0 | 169826 | 28672 | 33.90 | 1174.06 |
| Windows | list | 11 | 212267 | 46592 | 49.08 | 1014.91 |
| Windows | case | 12 | 336936 | 66048 | 56.68 | 1311.09 |
| Windows | task | 14 | 240378 | 60928 | 53.68 | 1099.63 |
| Linux WSL | minimal | 0 | 169630 | 22240 | 16.39 | 321.77 |
| Linux WSL | list | 11 | 212135 | 36048 | 237.44 | 579.92 |
| Linux WSL | case | 12 | 336804 | 56432 | 241.21 | 620.94 |
| Linux WSL | task | 14 | 239854 | 54488 | 238.83 | 768.45 |
| macOS | minimal | 0 | 169838 | 35432 | 3.02 | 72.63 |
| macOS | list | 11 | 211831 | 37432 | 5.74 | 125.28 |
| macOS | case | 12 | 336500 | 70360 | 6.09 | 135.82 |
| macOS | task | 14 | 239966 | 57000 | 6.04 | 176.82 |

On Windows, the package-build subtest needed the harness temporary directory
under the workspace and execution outside the filesystem sandbox so LLD could
write its temporary executable. The retained compiler and its standard library
were not modified.
