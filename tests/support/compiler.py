"""Compiler installation and native probe flags."""
import os


def toolchain(compiler):
    if os.name != "nt":
        return ["/usr/bin/clang", "-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
    cc = compiler.parent / "llvm/bin/clang.exe"
    return [cc, "--no-default-config", "--target=x86_64-w64-windows-gnu",
            "--sysroot=" + str(compiler.parent / "mingw"),
            "--ld-path=" + str(cc.with_name("ld.lld.exe")), "-rtlib=libgcc", "-static"]


def probe_command(compiler, cc):
    """Keep the selected C compiler and the Windows installation flags together."""
    if os.name == "nt":
        return [cc.resolve(), *toolchain(compiler.resolve())[1:]]
    return [cc.resolve()]
