# Source and notice review for the local candidate

> **Status:** current · **Authority:** implementation · **Owner:** compiler team

The local candidate has a separate third-party source companion. Keep
the source ZIP, platform archives, package tables, notices and checksums
together. This review covers the toolchains in this build. It does not
authorize publication, certify legal compliance or cover applications
built from separate GUI, font, database or inference kits.

## Contents

* Windows ships 20 MSYS2 inputs from 12 source packages. The original
  binary package SHA-256 and license declarations are in
  `windows-packages.json`. The source mapping in `windows.json` uses
  the matching binary package's `.PKGINFO` base and version. Clang,
  compiler-rt, LLD and related LLVM libraries share the LLVM recipe.
  LLDB has a separate one. The GCC recipe supplies libgcc and libstdc++.
  The winpthreads recipe supplies libwinpthread.
* The Windows source files and detached signatures came from the
  [MSYS2 source archive](https://repo.msys2.org/mingw/sources/). Each
  contains a PKGBUILD and source inputs. MinGW headers, CRT and
  winpthreads include Git objects. Verification used the
  [MSYS2 keyring](https://www.msys2.org/dev/keyring/) and checked the
  signer against the release-time revocation list.
* Linux records 24 Ubuntu binary package entries from 13 source
  packages. The inventory conservatively includes owners of shared
  toolchain directories. See `linux-packages.tsv` for exact source
  versions and matching notices. The 43 source files include Debian
  control files, upstream archives and packaging patches. The verifier
  authenticates the repository indexes, then verifies file lengths and
  SHA-256 digests. It checks all required version pairs. The
  [Ubuntu snapshots](https://snapshot.ubuntu.com/) from 2026-08-01
  and 2026-12-17 supply historical metadata for libxml2 and glibc.
* The companion includes the actual staging recipes, signed Ubuntu
  metadata, release-time verification keyrings and common license
  texts. The platform archives contain component notices under
  `llvm/licenses`. The Meo license, tomlc17 notice, provenance and
  Unicode data licenses remain in the relevant payloads.
* macOS ships no Apple compiler or SDK. The optional author installation
  is generated locally from Xcode. No Microsoft editor installation,
  temporary Linux test debugger, signing key or private repository
  bundle belongs in the source companion.

## Review by component

| Component | Delivery decision |
| --- | --- |
| Meo, VSIX, tomlc17 and Unicode data | Retain the Apache terms, MIT text, attribution, upstream record and Unicode notices. Check generated data together with the installed library. |
| LLVM, Clang, compiler-rt, LLD, LLDB | Keep the [LLVM notices and exceptions](https://llvm.org/docs/DeveloperPolicy.html#copyright-license-and-patents) with each staged tool and preserve the upstream build recipes. |
| GCC, libgcc and libstdc++ | Supply source and packaging patches. Evaluate the [runtime exception](https://www.gnu.org/licenses/gcc-exception-3.1.html) separately for eligible compiled applications. Do not apply it to the entire compiler distribution. |
| glibc, libiconv and LGPL components | Preserve license texts, source and modifications. Keep shared libraries replaceable. For static use, review relinking materials, application objects and terms separately under the [LGPL](https://opensource.org/license/lgpl-2.1). |
| Kernel userspace headers, MinGW headers, CRT and winpthreads | Keep header-specific notices, exceptions, source and build inputs. Review the actual portions redistributed and any changes to them. |
| libffi, libxml2, libedit, libbsd, libmd, ncurses, XZ, zlib and zstd | Preserve notices and component-specific license choices. The source companion includes the complete matching source packages even when only a shared library was staged. |

## Verification and rebuild

Extract the source ZIP. Run the following from its parent on Linux with
Python 3.10+ and gpgv. Use the trusted checkout copy of the verifier and
compare the release identity with an independently retained digest.

```sh
python3 scripts/check_release_sources.py sources verified
```

The companion also contains a copy of the verifier. The check rejects
a missing component, a changed source, a mismatched notice inventory or
an unexpected signing key. The included trust material captures this
review date. Refresh the upstream trust review before public delivery.

To review or rebuild an MSYS2 package, unpack its source archive on a
matching MSYS2 builder and inspect PKGBUILD, patches and source inputs.
Use the matching architecture and build environment. For Ubuntu, use
`dpkg-source -x` on the selected .dsc beside its associated tarballs or
diff. Inspect `debian/copyright`, `debian/control`, patches and
`debian/rules` before rebuilding in the matching Ubuntu environment.
The included Meo staging scripts specify header and runtime selection,
directory layout and the generated Linux compiler launcher. The Windows
toolchain keeps its pinned debugger inventory. Regenerate and verify
the installation manifest after a rebuild. The check verifies source delivery. Binary
reproducibility remains untested.

Before any later publication, provide the matching source with the
binaries at the same access point and preserve the relevant notices.
Review the applicable source and installation information requirements
under [GPL version 2](https://opensource.org/license/gpl-2-0) and
[GPL version 3](https://opensource.org/license/gpl-3.0), along with
actual linking and modification choices. The source bundle must remain
available for the required distribution period. Recheck the release
gates independently of third-party package signatures. The Meo
candidate itself remains unsigned.

---

[Compiler and contributor guide](README.md) · [Documentation index](../README.md)
