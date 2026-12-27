#include "release.hpp"
#include <regex>

namespace bindgen {
static V matches(const string &input, string pattern) {
    std::regex re(pattern);
    V result = arr();
    for (std::sregex_iterator it(input.begin(), input.end(), re), last; it != last; ++it)
        result.add((*it)[1].str());
    return result;
}
static V metadata(Review &tool, const fs::path &file, V readers) {
    auto os = tool.tool.at("os");
    string base = file.filename().string();
    auto query = [&](string name, V args) {
        auto exe =
            os == "windows" ? tool.home / "llvm/bin/llvm-objdump.exe" : fs::path("/usr/bin") / name;
        if (!readers.contains(exe.filename().string()))
            readers.put(exe.filename().string(), hash(read(exe, 256 * 1024 * 1024)));
        try {
            return run(V::path(tool.root), arr({V::path(exe)}).extend(args).add(V::path(file))).text;
        } catch (const Error &error) {
            fail(base + ": cannot read " + name + " metadata: " + error.what());
        }
    };
    V bindings = obj(), names, exports, imports = arr(), runtime = arr(), required = obj();
    string system;
    if (os == "windows") {
        auto info = query("llvm-objdump", arr({"-p"}));
        check(info.find("file format coff-x86-64") != string::npos &&
                  info.find("\tDLL\n") != string::npos &&
                  matches(info, "DLL name: ([^\n]+)") == arr({base}),
              base + ": require matching DLL export name");
        names = matches(info, "DLL Name: ([^\n]+)");
        for (auto block : V(info).method("split", {"DLL Name: "}).slice(1, V(), 1).items()) {
            auto pair = block.method("split", {"\n", 1});
            bindings.put(pair.at(0), matches(pair.at(1).method("split", {"Export Table:"}).at(0).text,
                                             "\n +[0-9]+ +(\\S+)"));
        }
        exports = matches(V(info).method("split", {"Export Table:"}).at(-1).text,
                          "\n +[0-9]+ +0x[0-9a-f]+ +(\\S+)");
        system =
            R"((kernel32|ntdll|msvcrt|ucrtbase|advapi32|user32|ws2_32|api-ms-win-[\w-]+|ext-ms-win-[\w-]+)\.dll)";
    } else if (os == "linux") {
        auto info = query("readelf", arr({"-h", "-d", "--dyn-syms", "--wide"}));
        check(info.find("Advanced Micro Devices X86-64") != string::npos &&
                  std::regex_search(info, std::regex("Type:\\s+DYN")) &&
                  matches(info, R"(\(SONAME\).*?\[(.*?)\])") == arr({base}) &&
                  !std::regex_search(
                      info, std::regex(R"(\((RPATH|RUNPATH|FILTER|AUXILIARY|AUDIT|DEPAUDIT)\))")),
              base + ": require matching SONAME without loader overrides");
        names = matches(info, R"(\(NEEDED\).*?\[(.*?)\])");
        exports = matches(info, R"(\b(?:FUNC|OBJECT)\s+GLOBAL\s+DEFAULT\s+\d+\s+([^@\s]+))");
        V needed = arr();
        for (auto s : matches(info, R"(\bGLOBAL\s+DEFAULT\s+UND\s+(\S+))").items())
            if (s.text.find("@GLIBC_") == string::npos && s.text.find("@GCC_") == string::npos)
                needed.add(s);
        bindings.put("", needed);
        system = R"((lib(c|m|dl|pthread|rt)\.so\.[0-9]+|ld-linux-x86-64\.so\.2))";
    } else {
        auto info = query("otool", arr({"-hv", "-l"}));
        string identity = "@loader_path/" + base;
        check(std::regex_search(info, std::regex("ARM64", std::regex::icase)) &&
                  info.find("DYLIB") != string::npos && info.find("LC_RPATH") == string::npos &&
                  matches(info, R"(cmd LC_ID_DYLIB\s+cmdsize \d+\s+name (.*?) \(offset)") ==
                      arr({identity}),
              base + ": require arm64 dylib with identity " + identity);
        names = matches(
            info,
            R"(cmd LC_(?:LOAD|REEXPORT|LOAD_WEAK|LOAD_UPWARD|LAZY_LOAD)_DYLIB\s+cmdsize \d+\s+name (.*?) \(offset)");
        exports = V(query("nm", arr({"-gUj"}))).method("splitlines");
        auto undefined = query("nm", arr({"-mu"}));
        for (auto lib : names.items())
            if (lib.text.find("@loader_path/") == 0) {
                auto symbols = arr();
                for (auto line : V(undefined).method("splitlines").items())
                    if (line.text.find("(from " + path(lib).stem().string() + ")") != string::npos)
                        symbols.extend(matches(line.text, R"(external (\S+) )"));
                bindings.put(path(lib).filename().string(), symbols);
            }
        system = R"(/(usr/lib/[\w.+-]+\.dylib|System/Library/Frameworks/[\w./+-]+))";
    }
    std::regex allowed(system, os == "windows" ? std::regex::icase : std::regex::ECMAScript);
    for (auto name : names.items()) {
        if (std::regex_match(name.text, allowed) && name.text.find("..") == string::npos) {
            runtime.add(name);
            continue;
        }
        if (os == "macos") {
            check(name.text.find("@loader_path/") == 0, base + ": unsupported install name " + name.text);
            name = name.text.substr(13);
        }
        check(name && name.text.find_first_of("/\\:") == string::npos,
              base + ": invalid loader dependency " + name.text);
        imports.add(name);
    }
    check(bool(exports), base + ": no exported symbols");
    for (auto k : bindings.items())
        if (!k || imports.contains(k))
            required.put(k, builtin("sorted", {bindings.at(k)}));
    return obj({{"imports", builtin("sorted", {imports})},
                {"exports", builtin("sorted", {exports})},
                {"system", builtin("sorted", {runtime})},
                {"required", required}});
}
V providers(Review &review, V readers) {
    V result = obj(), names = obj(), symbols = obj();
    auto os = review.tool.at("os");
    for (auto file : review.libraries.items()) {
        auto p = path(file);
        if (p.extension() == ".a")
            continue;
        string key = rel(p, review.root);
        V name = p.filename().string(), fold = name.method("lower");
        check(bool(pattern("fullmatch", {os == "linux"     ? R"(.+\.so(?:\.\d+)*)"
                                         : os == "windows" ? R"(.+\.dll)"
                                                           : R"(.+\.dylib)",
                                         name})),
              key + ": incompatible provider");
        check(!names.contains(fold), key + ": conflicting provider name");
        names.put(fold, name);
        auto entry = metadata(review, p, readers);
        for (auto symbol : entry.at("exports").items()) {
            check(!symbols.contains(symbol), key + ": conflicting provider for " + symbol.text);
            symbols.put(symbol, fold);
        }
        result.put(key, entry);
    }
    for (auto key : result.items()) {
        auto entry = result.at(key), required = entry.at("required");
        for (auto name : entry.at("imports").items()) {
            auto found = names.get(name.method("lower"));
            check(found && (os == "windows" || found == name),
                  key.text + ": missing transitive provider " + name.text);
        }
        for (auto lib : required.items())
            for (auto symbol : required.at(lib).items())
                check(symbols.contains(symbol) && (!lib || symbols.at(symbol) == lib.method("lower")),
                      key.text + ": missing transitive symbol " + symbol.text);
        for (auto sys : entry.at("system").items())
            check(!names.contains(V(path(sys).filename().string()).method("lower")),
                  key.text + ": shadows system provider " + sys.text);
    }
    return result;
}
} // namespace bindgen
