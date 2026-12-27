#include "project.hpp"
#include <regex>

namespace bindgen {
static bool located(V row, const string &error) {
    for (auto pair : {std::pair<string, string>{"meo", "meo"}, {"h", "header"}, {"c", "unit"}}) {
        auto line = row.get(pair.second + "_line");
        if (!line)
            continue;
        std::regex at("bindings\\." + pair.first + ":([0-9]+):");
        for (std::sregex_iterator i(error.begin(), error.end(), at), end; i != end; ++i) {
            auto n = std::stoi((*i)[1]);
            if (line.index() <= n && n <= row.get(pair.second + "_end", line).index())
                return true;
        }
    }
    return false;
}
static void probe(const fs::path &compiler, const fs::path &work, const fs::path &target, string module,
                  V rows, V delivery) {
    auto build = [&](fs::path cwd, V args) {
        try {
            run(V::path(cwd), arr({V::path(compiler)}) + args);
        } catch (const Error &e) {
            string error = e.what();
            for (auto symbol : rows.items()) {
                auto row = rows.at(symbol);
                auto has = [&](V v) { return v && error.find(v.str()) != string::npos; };
                bool found = row.contains("event_for") && has(symbol);
                if (row.contains("external")) {
                    auto exports = row.get("exports", obj());
                    found =
                        found || has(row.at("external")) || has(row.at("local")) || located(row, error);
                    for (auto key : exports.items())
                        found = found || has(key) || has(exports.at(key));
                }
                if (found)
                    error += "\n" + row.at("source").str() + ": functions." + symbol.text;
            }
            fail(error);
        }
    };
    build(work, arr({"create", "cli", "verifybindings"}));
    auto app = work / "verifybindings", pkg = work / "check";
    if (delivery) {
        fs::copy(target.parent_path(), pkg, fs::copy_options::recursive);
        build(pkg / path(delivery.at("project")), arr({"build", "--locked", "--offline"}));
        pkg /= module;
    } else
        fs::copy(target, pkg, fs::copy_options::recursive);
    auto append = [](fs::path file, string s) { write(file, read(file) + s); };
    string name = "meo_verify_" + module, refs = "\nint " + name + "(void) {\n";
    append(pkg / "bindings.h", "int " + name + "(void);\n");
    size_t i = 0;
    for (auto key : rows.items()) {
        auto row = rows.at(key);
        if (!row.contains("external"))
            continue;
        auto names =
            row.contains("exports") ? row.at("exports").method("values") : arr({row.at("external")});
        for (auto n : names.items())
            refs += "    __typeof__(&" + n.text + ") volatile ref" + std::to_string(i++) + " = &" +
                    n.text + ";\n";
    }
    append(pkg / "bindings.c", refs + "    return 1;\n}\n");
    append(pkg / "src" / module / "bindings.meo",
           "extern \"C\" c_int " + name + "();\npublic int64 verifyBindings() { unsafe { return " + name +
               "(); } }\n");
    append(app / "meo.toml", "\n[dependencies]\n" + module + "={path=\"../" + rel(pkg, work) + "\"}\n");
    write(app / "src/verifybindings/main.meo", "module verifybindings;\nimport " + module +
                                                   " as pkg;\nvoid main() { pkg.verifyBindings(); }\n");
    build(app, arr({"build"}));
}

static void publish_image(const fs::path &work, const fs::path &dest, V pointer) {
    auto final = dest / ("release-" + work.filename().string().substr(7));
    auto next = work / "next.json";
    write(next, json(pointer));
    check(!fs::exists(final), "release name collision");
    fs::rename(work / "image", final);
    try {
        if (std::getenv("MEO_BIND_INTERRUPT_PUBLICATION"))
            fail("interrupted before pointer replacement");
        replace_file(next, dest / "current.json");
    } catch (...) {
        std::error_code error;
        fs::remove_all(final, error);
        if (error)
            std::fprintf(stderr, "meo-bind: failed to remove unpublished image\n");
        throw;
    }
}
static void copy_checked(const fs::path &from, const fs::path &to, V expected) {
    fs::create_directories(to.parent_path());
    check(!fs::exists(to), to.u8string() + ": colliding release file");
    fs::copy_file(from, to);
    check(hash(read(to)) == expected.str(), from.u8string() + ": changed while staging");
}
void Review::commit(V name, V approved, fs::path dest) {
    auto config = toml(package / "meo.toml"), pkg = config.at("package"), module = pkg.at("name");
    auto report = approved.at("report"), contracts = approved.at("contracts"),
         plan = report.get("delivery");
    check(pkg.at("kind") == "library" && pattern("fullmatch", {"[A-Za-z][A-Za-z0-9_]*", module}),
          "expected a named library package");
    string relative = rel(inside(root, path(name)), package);
    check(bool(pattern("fullmatch", {"[a-zA-Z0-9_./ -]+", relative})), "unsupported entry header path");
    V allowed =
        arr({"source", "headers", "units", "defines", "include_dirs", "libraries", "linked_symbols"});
    if (plan)
        allowed.add("platform");
    for (auto key : native.items())
        check(allowed.contains(key), "unexpected native setting " + key.text);
    auto headers = native.get("headers");
    check((plan || !config.get("dependencies")) && native.get("source") == "bindings.h" &&
              (headers == arr({"bindings.h"}) || headers == arr({relative, "bindings.h"})) &&
              native.get("units", arr()).contains("bindings.c"),
          "expected a self-contained library with source bindings.h and units including bindings.c");
    for (auto key : contracts.items()) {
        auto entry = contracts.at(key);
        if (entry.contains("result"))
            for (auto item : (arr({entry.at("result")}) + entry.at("parameters")).items())
                if (item.at("decision").at("kind") == "record")
                    check(headers == arr({relative, "bindings.h"}),
                          "include the reviewed record definitions with headers=[\"" + relative +
                              "\", \"bindings.h\"]");
    }
    auto rendered = r_render(module, relative, report, contracts), files = rendered.at(0),
         rows = rendered.at(1);
    for (auto file : files.items())
        check(!fs::exists(package / path(file)) && !fs::is_symlink(package / path(file)),
              file.str() + ": would shadow an author file");
    dest = fs::weakly_canonical(dest);
    check(!below(dest, package), "publish outside the author package");
    for (auto &p : visited)
        check(!below(dest, p), "publish outside the delivered packages");
    fs::create_directories(dest);
    auto pointer = dest / "current.json";
    string format = "meo-c-bindings-1";
    check(!fs::is_symlink(pointer), "unrelated publication pointer");
    if (fs::exists(pointer)) {
        auto old = document(pointer);
        check(old.get("format") == format && old.get("module") == module,
              "unrelated publication pointer");
    }
    Temporary work(dest);
    auto image = work.path / "image";
    if (plan)
        image /= "workspace";
    auto target = image / path(module);
    std::map<fs::path, V> originals;
    if (plan)
        originals[root / path(plan.at("config"))] = plan.at("configuration");
    for (auto key : (plan ? plan.at("files") : inputs).items()) {
        if (key.text.find("@install/") == 0 || path(key).is_absolute())
            continue;
        auto source = inside(root, path(key));
        check(plan || below(source, package), "outside package: " + key.text);
        copy_checked(source, plan ? image / path(key) : target / source.lexically_relative(package),
                     inputs.at(key));
        originals[source] = inputs.at(key);
    }
    if (plan) {
        auto packages = plan.at("packages");
        for (auto key : packages.items())
            for (auto d : packages.at(key).at("native").get("include_dirs", arr()).items())
                fs::create_directories(image / path(key) / path(d));
        for (auto key : plan.at("providers").items())
            for (auto folder : {"build", "build/debug"})
                copy_checked(image / path(key),
                             image / path(plan.at("project")) / folder / path(key).filename(),
                             inputs.at(key));
    } else {
        for (auto &file : fs::recursive_directory_iterator(inside(package, "src"))) {
            auto source = file.path();
            if (source.extension() != ".meo")
                continue;
            inside(package, source);
            originals[source] = hash(read(source));
            copy_checked(source, target / source.lexically_relative(package), originals[source]);
        }
        for (auto d : native.get("include_dirs", arr()).items())
            fs::create_directories(target / inside(package, path(d)).lexically_relative(package));
        originals[inside(root, path(report.at("provider").at("path")))] =
            report.at("provider").at("sha256");
    }
    check(fs::is_directory(target / "src" / path(module)), "missing author module");
    for (auto file : files.items()) {
        auto out = (target / path(file)).lexically_normal();
        check(below(out, target) && !fs::exists(out), file.str() + ": colliding generated input");
        write(out, files.at(file).text);
    }
    if (std::getenv("MEO_BIND_FAIL_ALLOCATION"))
        throw std::bad_alloc();
    write(image / "bindings.json", json(rows));
    probe(compiler, work.path, target, module.text, rows, plan);
    string final = "release-" + work.path.filename().string().substr(7);
    V next = obj(
        {{"format", format}, {"module", module}, {"image", final}, {"review", approved.at("review_id")}});
    if (plan) {
        next.update(seal(image, approved));
        next.put("image", final + "/workspace");
        next.put("archive", final + "/bundle.zip");
    }
    for (auto &pair : originals)
        check(hash(read(pair.first)) == pair.second.str(),
              pair.first.u8string() + ": changed during validation");
    publish_image(work.path, dest, next);
}

void Review::stage(V project, const fs::path &dest, V pin) {
    verify(project, pin);
    auto app = inside(root, path(project));
    auto program = toml(app / "meo.toml").at("package").at("name").text + compiler.extension().string();
    auto files = arr({V::path(inside(app, fs::path("build") / program))});
    for (auto item : options.at("ship").items()) {
        auto lib = V::path(inside(root, path(item)));
        check(libraries.contains(lib), "undeclared shipment: " + item.str());
        files.add(lib);
    }
    for (auto lib : libraries.items())
        if (path(lib).extension() != ".a" && !files.contains(lib))
            fail("staging requires explicit --ship for " + path(lib).filename().string());
    fs::create_directories(dest);
    Temporary work(dest);
    std::set<string> names;
    for (auto f : files.items()) {
        auto base = path(f).filename();
        check(names.insert(V(base.string()).method("lower").text).second,
              "staging collision: " + base.string());
        copy_checked(path(f), work.path / "image" / base, hash(read(path(f))));
    }
    publish_image(
        work.path, dest,
        obj({{"image", "release-" + work.path.filename().string().substr(7)}, {"program", program}}));
}
} // namespace bindgen
