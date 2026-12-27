#include "project.hpp"
#include <regex>
#include <sstream>
#include <iostream>
namespace bindgen {
fs::path inside(const fs::path &root, const fs::path &name) {
    fs::path p = fs::canonical(root / name);
    check(below(p, root), name.u8string() + ": outside " + root.u8string());
    return p;
}
V document(const fs::path &file) {
    try {
        auto v = parse(read(file));
        check(v.object(), "expected a JSON object");
        return v;
    } catch (const Error &e) {
        fail(file.u8string() + ": " + e.what());
    }
}
void publish(const fs::path &file, const string &data) {
    auto target = fs::absolute(file);
    fs::create_directories(target.parent_path());
    Temporary stage(target.parent_path());
    write(stage.path / "next", data);
    replace_file(stage.path / "next", target);
}
static string strip(string s) { return V(std::move(s)).method("strip").text; }
Review::Review(V opts) : options(opts) {
    check(!std::getenv("MEO_CLANG"), "unset MEO_CLANG for installed toolchain review");
    for (auto name : {"CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "LIBRARY_PATH"}) {
#ifdef _WIN32
        _putenv_s(name, "");
#else
        unsetenv(name);
#endif
    }
    root = fs::canonical(path(opts.at("root")));
    compiler = fs::canonical(path(opts.at("compiler")));
    home = compiler.parent_path();
    auto bin = home / "llvm/bin", cc = bin / ("clang" + compiler.extension().string());
    V tools = obj();
    for (auto file : {cc, bin / "clang.real", bin / "ld.lld", bin / "ld.lld.exe"})
        if (fs::is_regular_file(file))
            tools.put(file.filename().string(), hash(read(file, 768 * 1024 * 1024)));
    V args = arr({V::path(cc)});
#ifdef _WIN32
    string os = "windows";
    args.extend(arr({"--no-default-config", "--target=x86_64-w64-windows-gnu",
                     "--sysroot=" + (home / "mingw").u8string()}));
#elif defined(__APPLE__)
    string os = "macos";
#else
    string os = "linux";
#endif
    tool = obj(
        {{"root", V::path(root)}, {"os", os}, {"cc", args}, {"dependencies", obj()}, {"clang", tools}});
    string target = strip(clang(tool, arr({"-dumpmachine"})).text);
    string arch = target.substr(0, target.find('-'));
    tool.put("target", target);
    tool.put("platform", os + "-" + (arch == "aarch64" ? "arm64" : arch));
    tool.put("version", clang(tool, arr({"--version"})).method("splitlines").at(0));
}
void Review::record(fs::path file) {
    file = fs::canonical(file);
    string key;
    if (below(file, home / "llvm") || below(file, home / "mingw"))
        key = "@install/" + rel(file, home);
    else if (below(file, root))
        key = rel(file, root);
    else if (below(file, home))
        key = "@install/" + rel(file, home);
    else if (tool.at("os") != "windows" && below(file, "/usr"))
        key = file.u8string();
    else
        fail("uncontained include " + file.u8string());
    tool.at("dependencies").put(V::path(file), key);
    if (!inputs.contains(key))
        inputs.put(key, hash(read(file)));
}
V Review::settings(const fs::path &folder, V config) {
    V result = arr(), dirs = config.get("include_dirs", arr()), defs = config.get("defines", obj());
    check(dirs.kind == V::Array && (!config.contains("include_dirs") || dirs),
          "invalid native.include_dirs");
    for (auto &name : dirs.items()) {
        check(name.kind == V::String && name && name.text.front() != '\\' &&
                  name.text.find_first_of(":\r\n\"") == string::npos,
              "invalid native.include_dirs path");
        auto dir = inside(folder, path(name));
        check(!path(name).is_absolute() && fs::is_directory(dir) && dir != folder &&
                  !result.contains(V::path(dir)),
              "invalid native.include_dirs path: " + name.str());
        result.add("-I").add(V::path(dir));
    }
    check(defs.object() && (!config.contains("defines") || defs), "invalid native.defines");
    for (auto &name : defs.items()) {
        auto value = defs.at(name);
        check(pattern("fullmatch", {"[A-Z][A-Z0-9_]*", name}) && name.text.find("MEO_") != 0 &&
                  value.kind == V::Number && value >= INT_MIN && value <= INT_MAX,
              "invalid native.defines entry: " + name.str());
        result.add("-D" + name.text + "=(" + value.str() + ")");
    }
    if (config.contains("platform")) {
        auto frameworks = config.at("platform").at("macos").at("frameworks");
        check(config.at("platform").size() == 1 && config.at("platform").at("macos").size() == 1 &&
                  frameworks.kind == V::Array && frameworks &&
                  builtin("set", {frameworks}).size() == frameworks.size(),
              "invalid native.platform.macos.frameworks");
        for (V name : frameworks.items()) {
            check(bool(pattern("fullmatch", {"[A-Za-z][A-Za-z0-9_]*", name})), "invalid SDK framework");
            if (tool.at("os") == "macos")
                record(home / "llvm/sysroot/MacOSX.sdk/System/Library/Frameworks" /
                       (name.text + ".framework") / (name.text + ".tbd"));
        }
    }
    return result;
}
void Review::scan(const fs::path &folder, const fs::path &file, V opts, V includes, bool header) {
    V cmd = arr({"-std=c99", "-x", "c", "-M", "-MT", "review"}).extend(opts);
    for (V include : includes.items())
        cmd.add("-include").add(include);
    if (header)
        cmd.add("-include").add(V::path(file)).add("-");
    else
        cmd.add(V::path(file));
    auto deps = clang(tool, cmd, "").method("replace", {"\\\n", " "}).method("replace", {"$$", "$"}).text;
    size_t i = deps.find("review:");
    check(i != string::npos, "missing Clang dependency list");
    for (i += 7; i < deps.size();) {
        if (isspace((unsigned char)deps[i])) {
            ++i;
            continue;
        }
        string name;
        while (i < deps.size() && !isspace((unsigned char)deps[i])) {
            if (deps[i] == '\\' && i + 1 < deps.size() &&
                string(" \t#").find(deps[i + 1]) != string::npos)
                ++i;
            name += deps[i++];
        }
        auto dep = fs::canonical(root / fs::u8path(name));
        check(!below(dep, root) || below(dep, folder) || below(dep, home / "llvm") ||
                  below(dep, home / "mingw"),
              "include outside package: " + dep.u8string());
        record(dep);
    }
}
fs::path Review::header(V name) {
    auto file = inside(root, path(name));
    check(fs::is_regular_file(file), "expected a header file inside the workspace");
    package = root;
    native = obj();
    for (auto dir = file.parent_path();; dir = dir.parent_path()) {
        if (fs::is_regular_file(dir / "meo.toml")) {
            package = dir;
            auto manifest = inside(dir, "meo.toml");
            record(manifest);
            native = toml(manifest).get("native", obj());
            break;
        }
        if (dir == root)
            break;
    }
    flags = settings(package, native);
    tool.put("dependencies", obj());
    scan(package, file, flags, arr(), true);
    return file;
}

void Review::provider_units() {
    if (native.get("source") != "bindings.h" || !native.get("units", arr()).contains("bindings.c"))
        return;
    for (auto &name : native.get("libraries", arr()).items()) {
        auto p = inside(package, path(name));
        check(!path(name).is_absolute() && p.extension() == ".a" && read(p).find("!<arch>\n") == 0,
              "expected a regular static archive: " + name.str());
        record(p);
    }
    for (auto &name : native.at("units").items()) {
        if (name == "bindings.c")
            continue;
        auto p = inside(package, path(name));
        check(!path(name).is_absolute() && p.extension() == ".c", "invalid provider unit " + name.str());
        scan(package, p, flags, arr());
    }
}

V constants(V tool, V file, V flags, V names) {
    check(builtin("set", {names}).size() == names.size(), "duplicate constant name");
    auto cmd = arr({"-std=c99", "-x", "c"}).extend(flags).add("-include").add(file);
    auto macros = clang(tool, cmd + arr({"-E", "-dM", "-"}), "");
    string source = "enum __MeoIntegerValues {\n";
    int index = 0;
    for (auto &item : names.items()) {
        string s = item.str();
        check(bool(pattern("fullmatch", {"[A-Za-z][A-Za-z0-9_]*", item})), "invalid constant name: " + s);
        check(macros.text.find("#define " + s + "(") == string::npos,
              s + ": function-like macro requires an adapter");
        vector<string> parts = {"sizeof(" + s + ") * __CHAR_BIT__",
                                "((__typeof__(" + s + "))-1 < (__typeof__(" + s + "))0)"};
        for (int n = 0; n < 64; n += 16)
            parts.push_back("(((unsigned long long)((" + s + ") | 0) >> " + std::to_string(n) +
                            ") & 65535)");
        for (size_t i = 0; i < parts.size(); ++i)
            source += "__meo_" + std::to_string(index) + "_" + std::to_string(i) + " = (int)(" +
                      parts[i] + "),\n";
        ++index;
    }
    auto ast = parse(clang(tool,
                           cmd + arr({"-Werror=gnu-folding-constant", "-Werror=integer-overflow",
                                      "-Werror=shift-count-overflow", "-fsyntax-only", "-Xclang",
                                      "-ast-dump=json", "-"}),
                           source + "};\n")
                         .text);
    V values = obj(), result = obj(), enums = V::collection(V::Set);
    for (V node : ast.at("inner").items())
        if (node.at("kind") == "EnumDecl") {
            for (V entry : node.get("inner", arr()).items())
                if (entry.at("kind") == "EnumConstantDecl") {
                    if (node.get("name") == "__MeoIntegerValues")
                        values.put(entry.at("name"),
                                   builtin("int", {entry.at("inner").at(0).at("value")}));
                    else
                        enums.add(entry.at("name"));
                }
        }
    index = 0;
    for (V name : names.items()) {
        bool macro = macros.text.find("#define " + name.text + " ") != string::npos;
        check(macro != enums.contains(name),
              name.str() + ": expected an unambiguous enumerator or integer macro");
        string prefix = "__meo_" + std::to_string(index++) + "_";
        auto width = values.at(prefix + "0"), sign = values.at(prefix + "1");
        check(arr({8, 16, 32, 64}).contains(width), name.str() + ": unsupported integer width");
        Integer value = 0;
        for (int i = 0; i < 4; i++)
            value += values.at(prefix + std::to_string(i + 2)).num() << (16 * i);
        if (sign && value >= (Integer(1) << 63))
            value -= Integer(1) << 64;
        result.put(name, obj({{"kind", macro ? "macro" : "enumerator"},
                              {"width", width},
                              {"signed", bool(sign)},
                              {"value", V::integer(value)}}));
    }
    return result;
}
V Review::verify_constants(V name, V report) {
    auto expected = report.get("constants");
    check(expected.object() && expected, "missing reviewed constants");
    check(name == report.get("constant_header") && tool.at("target") == report.get("target"),
          "constant header or target changed");
    auto file = V::path(header(name));
    auto actual = constants(tool, file, flags, arr(expected.items()));
    string checks;
    for (V symbol : actual.items()) {
        V item = actual.at(symbol);
        for (auto &field : item.items()) {
            auto before = expected.at(symbol).get(field), now = item.at(field);
            check(before == now, name.str() + ": " + symbol.text + " " + field.text + " changed from " +
                                     before.str() + " to " + now.str());
        }
        string s = symbol.str();
        checks +=
            "_Static_assert(sizeof(" + s + ") * __CHAR_BIT__ == " + item.at("width").str() + ", \"" + s +
            " width\");\n"
            "_Static_assert(((__typeof__(" +
            s + "))-1 < (__typeof__(" + s + "))0) == " + (item.at("signed") ? "1" : "0") + ", \"" + s +
            " signedness\");\n"
            "_Static_assert((unsigned long long)((" +
            s + ") | 0) == " + std::to_string(uint64_t(item.at("value").num())) + "ULL, \"" + s +
            " value\");\n";
    }
    if (report.contains("provider"))
        provider_units();
    check(inputs == report.at("inputs") && tool.at("clang") == report.at("clang"),
          "constant inputs or toolchain changed");
    clang(
        tool,
        arr({"-std=c99", "-x", "c"}).extend(flags).extend(arr({"-include", file, "-fsyntax-only", "-"})),
        checks);
    return checks;
}
V Review::inspect(V name, V measured, V public_roots, V requested, V version, V config) {
    auto entry = V::path(header(name));
    V roots = arr();
    for (V dir : public_roots.items()) {
        auto p = inside(root, path(dir));
        check(!path(dir).is_absolute() && below(p, package) && fs::is_directory(p) &&
                  !roots.contains(V::path(p)),
              "public root must be a unique package directory");
        roots.add(V::path(p));
    }
    V values = measured ? constants(tool, entry, flags, measured) : obj();
    V report = r_discover(tool, entry, flags, roots, requested, values, V());
    report.put("target", tool.at("target"));
    report.put("clang", tool.at("clang"));
    report.put("inputs", inputs);
    if (measured) {
        report.put("constant_header", name);
        report.put("constants", values);
    }
    if (config) {
        check(bool(version), "--delivery requires --provider-version-file");
        report.put("delivery", shipment(config, version));
    }
    if (version) {
        auto file = inside(root, path(version));
        check(!path(version).is_absolute() && below(file, package),
              "expected a package-local provider version file");
        auto raw = read(file, 512), label = strip(raw);
        check(pattern("fullmatch", {"[A-Za-z0-9][A-Za-z0-9._+/-]{0,127}", label}) &&
                  !arr({"unknown", "latest", "todo"}).contains(V(label).method("lower")),
              "expected one explicit provider version");
        report.put("provider",
                   obj({{"path", rel(file, root)}, {"version", label}, {"sha256", hash(raw)}}));
        if (!config)
            provider_units();
        report.put("tools", obj({{"compiler", hash(read(compiler))},
                                 {"clang", tool.at("version")},
                                 {"meo-bind", hash(read(path(options.at("self"))))}}));
        report.put("inspection", id(report));
    }
    return report;
}
V Review::replay(const V &report, V name) {
    auto config = report.at("discovery");
    check(report.contains("provider") && report.contains("inspection"),
          "inspect with --provider-version-file before author review");
    auto fresh = inspect(name ? name : config.at("entry"), arr(report.get("constants", obj()).items()),
                         config.at("public_roots"), arr(config.at("requested").items()),
                         report.at("provider").at("path"), report.get("delivery", obj()).get("config"));
    if (id(fresh) != id(report))
        fail("inspection changed, review affected contracts again: " + json(r_changes(report, fresh)));
    return fresh;
}
V Review::decisions(V report, V choices) {
    V contracts = r_preview(report, r_expand(report, choices));
    V approved =
        obj({{"schema", 1}, {"report", report}, {"decisions", choices}, {"contracts", contracts}});
    approved.put("review_id", id(approved));
    return approved;
}
V Review::validate(V name, V approved) {
    check(approved.contains("review_id"),
          "run review first, the old header-wide answers are insufficient");
    check(approved.size() == 5, "unknown or conflicting review fields");
    check(approved.get("schema") == 1, "expected review schema 1");
    auto fresh = decisions(replay(approved.at("report"), name), approved.at("decisions"));
    check(fresh.at("contracts") == approved.at("contracts"), "expanded contracts changed");
    check(fresh.at("review_id") == approved.at("review_id"), "approved review changed");
    return fresh;
}
} // namespace bindgen
