// The installed recipes contain only pinned decisions, templates and typed
// operations. User files never become flags, shell text or executable scripts.
#include "project.hpp"
#include <iostream>
#ifdef _WIN32
#include <windows.h>
#endif
namespace bindgen {
namespace {
const char recipes[] =
#include "samples.inc"
    ;
V typed(V v) {
    if (!v.seq() && !v.object())
        return v;
    V result = v.object() ? V::collection(V::Tuple) : arr();
    for (auto x : (v.object() ? v.at("tuple") : v).items())
        result.add(typed(x));
    return result;
}
string operations(V recipe, const fs::path &package) {
    auto plan = recipe.at("plan"), signatures = plan.at("signatures");
    auto calls = r_reviewed_calls(signatures, arr(signatures.items()));
    auto decl = recipe.get("declarations");
    for (auto raw : plan.at("steps").items()) {
        auto a = typed(raw);
        if (a.at(0) == "wrapper") {
            auto proto = r_wrapper(calls, a.at(1), a.at(2), a.at(3), a.at(4), a.at(5), a.at(6), a.at(7),
                                   a.at(8), a.at(9), a.at(10));
            if (a.at(5) && decl)
                decl.add(proto);
        } else
            r_construct(calls, a.at(1), a.at(2), a.at(3), a.at(4), a.at(5), a.at(6), a.at(7));
    }
    if (decl)
        write(package / "panel.h", V("\n").method("join", {decl}).str() + "\n");
    return r_render_calls(calls).text;
}
fs::path tar() {
#ifdef _WIN32
    wchar_t dir[MAX_PATH];
    auto n = GetSystemDirectoryW(dir, MAX_PATH);
    check(n && n < MAX_PATH, "cannot find system tar");
    return fs::path(dir) / "tar.exe";
#else
    return "/usr/bin/tar";
#endif
}
fs::path ar(Review &tool) {
#ifdef _WIN32
    return tool.home / "llvm/bin/llvm-ar.exe";
#else
    return "/usr/bin/ar";
#endif
}
string symbols(V choices, string omitted = "") {
    string out;
    for (auto k : builtin("sorted", {choices}).items()) {
        if (!choices.at(k).contains("call") || k.text == omitted)
            continue;
        if (!out.empty())
            out += ", ";
        out += "\"" + k.text + "\"";
    }
    return "linked_symbols=[" + out + "]\n";
}
void widgets(Review &tool, V recipe, const fs::path &scratch, const fs::path &pkg,
             const fs::path &input) {
    auto vendor = scratch / "lvgl-9.6.1", objdir = scratch / "objects";
    fs::create_directory(objdir);
    run(V::path(scratch),
        arr({V::path(tar()), "-xf", V::path(input), "lvgl-9.6.1/src", "lvgl-9.6.1/include",
             "lvgl-9.6.1/lvgl.h", "lvgl-9.6.1/lv_version.h", "lvgl-9.6.1/LICENCE.txt"}));
    auto files = recipe.at("files");
    write(pkg / "tree.h", files.at("tree.h").text + "\n/*\n" + read(vendor / "LICENCE.txt") + "\n*/\n");
    write(scratch / "tree.h", files.at("tree.h").text);
    write(scratch / "provider.c", files.at("provider.c").text);
    write(scratch / "calls.h", operations(recipe, pkg));
    write(scratch / "registry.h", r_support_header("tree", 3).text);
    auto src = vendor / "src", mem = src / "stdlib/builtin/lv_mem_core_builtin.c";
    auto cc = tool.tool.at("cc") + recipe.at("flags");
    std::set<fs::path> sources;
    for (auto pattern : recipe.at("units").items()) {
        string mask = pattern.text;
        auto star = mask.find('*');
        if (star == string::npos)
            sources.insert(src / path(pattern));
        else {
            auto folder = src / mask.substr(0, star);
            for (auto &f : fs::recursive_directory_iterator(folder))
                if (f.path().extension() == ".c" &&
                    (mask[star + 1] == '*' || f.path().parent_path() == folder.parent_path()))
                    sources.insert(f.path());
        }
    }
    check(sources.erase(mem) && sources.size() == 185, "LVGL unit selection drift");
    run(V::path(objdir), cc + arr({"-Dlv_malloc_core=tree_malloc", "-Dlv_realloc_core=tree_realloc",
                                   "-Dlv_free_core=tree_free", "-c", V::path(mem)}));
    V batch = arr();
    for (auto &source : sources) {
        batch.add(V::path(source));
        if (batch.size() == 48 || source == *sources.rbegin()) {
            run(V::path(objdir), cc + arr({"-c"}) + batch);
            batch = arr();
        }
    }
    auto pack = [&](fs::path archive, V objects) {
#ifdef _WIN32
        for (auto name : objects.items()) {
            auto bytes = read(objdir / path(name));
            check(bytes.size() >= 20 && bytes.substr(0, 2) == "\x64\x86", "expected AMD64 COFF");
            bytes.replace(4, 4, 4, '\0');
            write(objdir / path(name), bytes);
        }
#endif
        run(V::path(objdir), arr({V::path(ar(tool)), "rcs", V::path(archive)}) + objects);
    };
    V objects = arr();
    for (auto &file : fs::directory_iterator(objdir))
        if (file.path().extension() == ".o" || file.path().extension() == ".obj")
            objects.add(file.path().filename().string());
    check(objects.size() == 186, "incomplete LVGL build");
    pack(pkg / "tree.a", builtin("sorted", {objects}));
    run(V::path(objdir), cc + arr({"-I", V::path(scratch), "-I", V::path(vendor), "-c",
                                   V::path(scratch / "provider.c"), "-o", "backend.o"}));
    pack(pkg / "tree.a", arr({"backend.o"}));
}
} // namespace
void sample(V options) {
    auto args = options.at("args"), name = args.at(0), recipe = parse(recipes).at(name);
    auto dest = fs::absolute(path(args.at(2))), input = fs::canonical(path(args.at(1)));
    check(!fs::exists(dest), "expected a new sample workspace");
    fs::create_directories(dest.parent_path());
    Temporary work(dest.parent_path());
    auto workspace = work.path / "author", pkg = workspace / path(name), src = pkg / "src" / path(name);
    fs::create_directories(src);
    options.put("root", V::path(workspace));
#ifdef _WIN32
    _putenv_s("ZERO_AR_DATE", "1");
#else
    setenv("ZERO_AR_DATE", "1", 1);
#endif
    Review tool(options);
    auto pinned = work.path / "input";
    fs::copy_file(input, pinned);
    check(hash(read(pinned, 128 * 1024 * 1024)) == recipe.at("sha256").str(),
          "expected the pinned " + name.text + " input");
    auto files = recipe.at("files"), choices = recipe.at("functions");
    write(src / "api.meo", files.at("api.meo").text);
    write(pkg / "VERSION", recipe.at("version").text + "\n");
    string header, manifest = "[package]\nname=\"" + name.text +
                              "\"\nkind=\"library\"\n[native]\nsource=\"bindings.h\"\nheaders=["
                              "\"bindings.h\"]\nunits=[\"bindings.c\"";
    if (name == "database") {
        header = "sqlite3.h";
        string prefix = "sqlite-amalgamation-3550000/";
#ifdef __linux__
        // GNU gzip reads a single local ZIP member from stdin. Only the
        // two known files in the digest-checked amalgamation are eligible.
        auto zip = read(pinned);
        auto word = [&](size_t pos, size_t width) {
            size_t value = 0;
            while (width)
                value = value * 256 + (unsigned char)zip.at(pos + --width);
            return value;
        };
        size_t extracted = 0;
        for (size_t i = 0; zip.compare(i, 4, "PK\003\004") == 0;) {
            size_t length = word(i + 26, 2), end = i + 30 + length + word(i + 28, 2) + word(i + 18, 4);
            check(end <= zip.size() && word(i + 6, 2) == 0, "unsupported amalgamation ZIP");
            string member = zip.substr(i + 30, length);
            if (member == prefix + "sqlite3.c" || member == prefix + header) {
                auto bytes = run(V::path(pkg), arr({"/usr/bin/gzip", "-dc"}), zip.substr(i, end - i));
                check(bytes.size() == word(i + 22, 4), "amalgamation member size changed");
                write(pkg / fs::path(member).filename(), bytes.text);
                ++extracted;
            }
            i = end;
        }
        check(extracted == 2, "missing amalgamation sources");
#else
        run(V::path(pkg), arr({V::path(tar()), "-xf", V::path(pinned), "--strip-components", "1",
                               prefix + "sqlite3.c", prefix + header}));
#endif
#ifdef _WIN32
        manifest += ",\"sqlite3.c\"]\n";
#else
        run(V::path(pkg), tool.tool.at("cc") + arr({"-std=c99", "-c", "sqlite3.c", "-o", "provider.o"}));
        run(V::path(pkg), arr({V::path(ar(tool)), "rcs", "provider.a", "provider.o"}));
        fs::remove(pkg / "provider.o");
        manifest += "]\nlibraries=[\"provider.a\"]\n" + symbols(choices, "sqlite3_prepare_v2");
#endif
    } else if (name == "canvas") {
        header = "panel.h";
        fs::copy_file(pinned, pkg / "nuklear.h");
        for (auto f : {"provider.c", "render.h"})
            write(pkg / f, files.at(f).text);
        write(pkg / "operations.h", operations(recipe, pkg));
        manifest += ",\"provider.c\"]\ndefines={" + recipe.at("defines").text + "}\n";
    } else {
        header = "tree.h";
        widgets(tool, recipe, work.path, pkg, pinned);
        manifest += "]\nlibraries=[\"tree.a\"]\n" + symbols(choices);
    }
    write(pkg / "meo.toml", manifest);
    auto entry = name.text + "/" + header;
    auto report = tool.inspect(entry, arr(), arr(), arr(choices.items()), name.text + "/VERSION", V());
    write(workspace / "inspect.json", json(report));
    write(workspace / "decisions.json", json(obj({{"schema", 1},
                                                  {"inspection", report.at("inspection")},
                                                  {"rules", obj()},
                                                  {"functions", choices}})));
    checkpoint();
    fs::rename(workspace, dest);
    std::cout << entry << '\n';
}
} // namespace bindgen
