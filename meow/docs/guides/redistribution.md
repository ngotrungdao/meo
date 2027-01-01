# Redistribution and notices

> **Status:** current · **Authority:** usage guide · **Owner:** applications

This is an unsigned local test candidate. Public distribution remains
blocked pending the security review, third-party source and notice review,
and signing decision. Use the installed license files for the actual terms.

## Shared files

* Meo compiler, standard packages, generated runtime, meo-bind and the Meo
  VSIX use Apache License 2.0. Retain LICENSE and changes to attribution.
* The compiler and std.toml use tomlc17. Keep notices/tomlc17/LICENSE
  (MIT) and UPSTREAM. Keep the Unicode License v3 with Unicode 17.0
  property data in stdlib/regex/src/regex/unicode.meo. Do not remove the
  Unicode notices in the text data sources.
* The VSIX targets VS Code 1.80 or newer. The editor and Git are separate
  installations. Python, Markdown and test tools are build prerequisites.
* The TLS and HTTP packages use host providers. There is no shipped
  libcurl, selectable curl backend or fallback transport. The independent
  C interop example remains a separate opt-in dependency.

## Windows x64

Check llvm/toolchain.json and llvm/licenses against the unpacked binaries.
The MSYS2 build uses LLVM 23.1.8-2, including Clang, LLVM tools, compiler-rt,
LLD, LLDB and their libraries. Keep their notices and review the
[LLVM license and exceptions](https://llvm.org/docs/DeveloperPolicy.html#copyright-license-and-patents).
The sysroot includes MinGW-w64 headers, CRT, GCC libraries, libstdc++,
libgcc and winpthreads. Additional dependencies include libffi, libiconv,
libxml2, xz, zlib and zstd. Preserve each component's license directory.
Verify corresponding source and relinking requirements for each actual
binary, including the scope of the [GCC Runtime Library Exception](https://www.gnu.org/licenses/gcc-exception-3.1.html).
The debugger is bundled. Schannel and the certificate APIs come from Windows.

## Linux x64

The build captures Clang, LLD, LLVM dependencies, Clang resource files,
glibc startup and runtime files, Linux userspace headers and GCC support
files. See llvm/TOOLCHAIN.txt and llvm/licenses for the host package
records. The host supplies the system loader, libc, libm, OpenSSL 3
(libssl.so.3 and its dependencies), trusted roots and kernel interfaces. LLDB
DAP, lldb-server and their non-system shared dependencies are bundled.
Record the exact matching source packages, licenses, build recipes,
modifications and any required source delivery for the actual binary set.
Review the [GPL](https://www.gnu.org/licenses/gpl-3.0.en.html) and
[LGPL](https://www.gnu.org/licenses/lgpl-2.1.en.html) components individually.
The copyright files alone do not complete this review.

## Experimental macOS arm64

Ship Meo, Meow, the shared package command, stdlib, open-source LLVM Clang,
LLD, LLDB DAP/server and their non-system runtime dependencies. The user
supplies Xcode Command Line Tools for the macOS SDK and Apple's system
debugserver under the applicable [Apple agreements](https://developer.apple.com/support/terms/).
The Clang wrapper selects the host SDK with `xcrun`. The host also supplies
Network.framework, Security and CoreFoundation. Do not include Apple binaries,
SDK files or debugserver from a developer installation. A system framework
can load its own system curl image.
## Separate examples

The core installation omits SDL3, Nuklear, HarfBuzz, SheenBidi, utf8proc,
SQLite, Genann and font files. Keep their separate package notices and
pins together. Recheck the actual fonts, SDKs and target-specific runtimes
before shipping an application. Desktop and mobile hardware checks remain
separate from compiler distribution.

---

[Application guides](../../../docs/guides/README.md) · [Documentation index](../../../docs/README.md)
