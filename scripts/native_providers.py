"""Read target loader metadata without loading or executing a vendor binary."""
import os
from pathlib import Path
import re
import subprocess

from native_contracts import require


def inspect(tool, path, tools, digest):
    def query(name, *args):
        binary = tool.cc.parent / "llvm-objdump.exe" if tool.os == "windows" else Path("/usr/bin") / name
        if binary.name not in tools:
            tools[binary.name] = digest(binary)
        result = subprocess.run([binary, *args, path], capture_output=True, text=True,
                                encoding="utf8", env=dict(os.environ, LC_ALL="C"))
        require(result.returncode == 0, f"{path}: cannot read {name} metadata: {result.stderr.strip()}")
        return result.stdout

    bindings = {}
    if tool.os == "windows":
        info = query("llvm-objdump", "-p")
        require("file format coff-x86-64" in info and "\tDLL\n" in info,
                f"{path}: expected Windows x64 DLL")
        require(re.findall(r"DLL name: ([^\n]+)", info) == [path.name],
                f"{path}: require matching DLL export name")
        names = re.findall(r"DLL Name: ([^\n]+)", info)
        for table in info.split("DLL Name: ")[1:]:
            name, body = table.split("\n", 1)
            bindings[name] = re.findall(r"^ +\d+ +(\S+)", body.split("Export Table:")[0], re.M)
        exports = re.findall(r"^ +\d+ +0x[0-9a-f]+ +(\S+)", info.split("Export Table:")[-1], re.M)
        system = re.compile(r"(kernel32|ntdll|msvcrt|ucrtbase|advapi32|user32|ws2_32|"
                            r"api-ms-win-[\w-]+|ext-ms-win-[\w-]+)\.dll", re.I)
    elif tool.os == "linux":
        info = query("readelf", "-h", "-d", "--dyn-syms", "--wide")
        require("Advanced Micro Devices X86-64" in info and re.search(r"Type:\s+DYN", info),
                f"{path}: expected Linux x64 shared object")
        require(re.findall(r"\(SONAME\).*?\[(.*?)\]", info) == [path.name] and
                not re.search(r"\((?:RPATH|RUNPATH|FILTER|AUXILIARY|AUDIT|DEPAUDIT)\)", info),
                f"{path}: require matching SONAME without loader overrides")
        names = re.findall(r"\(NEEDED\).*?\[(.*?)\]", info)
        exports = re.findall(r"\b(?:FUNC|OBJECT)\s+GLOBAL\s+DEFAULT\s+\d+\s+([^@\s]+)", info)
        # A versioned import is supplied by the system for this profile.
        # Local shared providers must expose plain, unversioned C symbols.
        bindings[""] = [symbol for symbol in re.findall(
            r"\bGLOBAL\s+DEFAULT\s+UND\s+(\S+)", info) if not re.search(r"@(?:GLIBC|GCC)_", symbol)]
        system = re.compile(r"(?:lib(?:c|m|dl|pthread|rt)\.so\.[0-9]+|ld-linux-x86-64\.so\.2)")
    else:
        info = query("otool", "-hv", "-l")
        identity = "@loader_path/" + path.name
        require(re.search(r"\bARM64\b", info, re.I) and "DYLIB" in info and
                re.findall(r"cmd LC_ID_DYLIB\s+cmdsize \d+\s+name (.*?) \(offset", info) == [identity]
                and "LC_RPATH" not in info, f"{path}: require arm64 dylib with identity {identity}")
        names = re.findall(r"cmd LC_(?:LOAD|REEXPORT|LOAD_WEAK|LOAD_UPWARD|LAZY_LOAD)_DYLIB"
                           r"\s+cmdsize \d+\s+name (.*?) \(offset", info)
        exports = query("nm", "-gUj").splitlines()
        imports = query("nm", "-mu")
        for lib in names:
            if lib.startswith("@loader_path/"):
                stem = re.escape(Path(lib).stem)
                bindings[Path(lib).name] = re.findall(
                    rf"external (\S+) \(from {stem}\)", imports)
        system = re.compile(r"/(?:usr/lib/[\w.+-]+\.dylib|System/Library/Frameworks/[\w./+-]+)")
    imports, runtime = [], []
    for name in names:
        if system.fullmatch(name) and ".." not in name:
            runtime.append(name)
            continue
        if tool.os == "macos":
            require(name.startswith("@loader_path/"), f"{path}: unsupported install name {name}")
            name = name[len("@loader_path/"):]
        require(name and "/" not in name and "\\" not in name and ":" not in name,
                f"{path}: invalid loader dependency {name}")
        imports.append(name)
    require(exports, f"{path}: no exported symbols")
    return dict(imports=sorted(imports), system=sorted(runtime), exports=sorted(exports),
                required={key: sorted(value) for key, value in bindings.items() if not key or key in imports})


def inventory(tool, digest):
    providers, tools, symbols, names = {}, {}, {}, {}
    for path in sorted(tool.libraries):
        key = path.relative_to(tool.root).as_posix()
        if path.suffix == ".a":
            continue
        pattern = dict(linux=r".+\.so(?:\.\d+)*", windows=r".+\.dll", macos=r".+\.dylib")[tool.os]
        require(re.fullmatch(pattern, path.name), f"{key}: incompatible provider for {tool.platform}")
        identity = path.name.casefold()
        require(identity not in names, f"{key}: conflicting provider name")
        names[identity] = path.name
        entry = inspect(tool, path, tools, digest)
        for symbol in entry["exports"]:
            require(symbol not in symbols, f"{key}: conflicting provider for {symbol}")
            symbols[symbol] = key
        providers[key] = entry
    for key, entry in providers.items():
        for name in entry["imports"]:
            require(name.casefold() in names and (tool.os == "windows" or names[name.casefold()] == name),
                    f"{key}: missing transitive provider {name}")
        for library, required in entry["required"].items():
            for symbol in required:
                provider = symbols.get(symbol)
                require(provider is not None and (not library or Path(provider).name.casefold() == library.casefold()),
                        f"{key}: missing transitive symbol {symbol} in {library or 'declared providers'}")
        for name in entry["system"]:
            require(Path(name).name.casefold() not in names, f"{key}: shadows system provider {name}")
    return providers, tools
