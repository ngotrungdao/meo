#include "release.hpp"
#include <regex>
#ifdef _WIN32
#include <windows.h>
#endif

namespace bindgen {
string portable(const string &name) {
    static const std::regex device("(con|prn|aux|nul|com[1-9]|lpt[1-9])(\\..*)?", std::regex::icase);
    const string reason = "invalid release path '" + name + "'";
    check(!name.empty() && name.find_first_of("\\:*?\"<>|") == string::npos, reason);
    for (unsigned char c : name)
        check(c >= 32 && c != 127, reason);
    for (auto part : V(name).method("split", {"/"}).items()) {
        check(part && part.text.back() != ' ' && part.text.back() != '.' &&
                  !std::regex_match(part.text, device),
              reason);
    }
    return collision_key(name);
}
fs::path local(const fs::path &root, string name, bool directory) {
    portable(name);
    auto file = root;
    for (auto part : fs::u8path(name)) {
        file /= part;
        bool linked = fs::is_symlink(file);
#ifdef _WIN32
        auto attr = GetFileAttributesW(file.c_str());
        linked = linked || (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_REPARSE_POINT));
#endif
        check(!linked, name + ": release links are unsupported");
    }
    check(directory ? fs::is_directory(file) : fs::is_regular_file(file),
          name + ": invalid release input");
    return file;
}
void Review::library(const fs::path &file) {
    check(fs::is_regular_file(file), "expected a regular native library " + file.u8string());
    libraries.add(V::path(file));
    record(file);
    archive_inputs(*this, file, bool(delivery));
}
void Review::visit(const fs::path &folder, bool shipping) {
    if (!visited.insert(folder).second)
        return;
    check(visited.size() <= 256, "package traversal budget exceeded");
    auto manifest = inside(folder, "meo.toml");
    record(manifest);
    auto data = toml(manifest), deps = data.get("dependencies", obj()), cfg = data.get("native", obj());
    string key = rel(folder, root);
    if (shipping) {
        check(key.find('/') == string::npos && key == data.at("package").at("name").str(),
              key + ": expected sibling package with matching name");
        local(root, key + "/meo.toml");
        check(!cfg.get("select"), key + ": conditional delivery needs an explicit active set");
        for (auto d : cfg.get("include_dirs", arr()).items())
            local(folder, d.str(), true);
        for (auto &item : fs::recursive_directory_iterator(local(folder, "src", true))) {
            if (item.is_symlink())
                fail(item.path().u8string() + ": release links are unsupported");
            if (item.path().extension() == ".meo")
                record(local(folder, rel(item.path(), folder)));
        }
    }
    for (auto dep : deps.items()) {
        auto name = deps.at(dep).at("path");
        if (shipping) {
            check(dep.text.find('/') == string::npos && name == "../" + dep.text,
                  key + ": expected a sibling local dependency " + dep.text);
            local(root, dep.text, true);
        }
        visit(inside(root, folder / path(name)), shipping);
    }
    auto allowed = arr({"source", "sources", "units", "headers", "libraries", "linked_symbols", "select",
                        "include_dirs", "defines", "platform"});
    for (auto name : cfg.items())
        check(allowed.contains(name),
              manifest.string() + ": unsupported inventory settings " + name.str());
    auto opts = settings(folder, cfg), rules = cfg.get("select", obj()), headers = arr(),
         matched = V::collection(V::Set);
    check(rules.object(), "native.select must be a table");
    for (string kind : {"headers", "source", "sources", "units", "libraries"}) {
        auto names =
            (kind == "source" && cfg.contains(kind)) ? arr({cfg.at(kind)}) : cfg.get(kind, arr());
        check(names.kind == V::Array, "expected native input list");
        for (auto item : names.items()) {
            if (shipping && folder == package &&
                ((item == "bindings.h" && (kind == "source" || kind == "headers")) ||
                 (item == "bindings.c" && kind == "units")))
                continue;
            auto name = item.method("replace", {"{target}", tool.at("platform")})
                            .method("replace", {"{os}", tool.at("os")});
            check(name.kind == V::String && !path(name).is_absolute(),
                  "absolute native input " + name.str());
            if (shipping)
                local(folder, name.str());
            if (rules.contains(item)) {
                matched.add(item);
                auto symbols = rules.at(item);
                check(symbols.kind == V::Array && symbols &&
                          builtin("set", {symbols}).size() == symbols.size(),
                      "invalid select rule for " + item.str());
                for (auto s : symbols.items())
                    check(s.kind == V::String && s, "invalid select rule for " + item.str());
                auto candidate = fs::weakly_canonical(folder / path(name));
                check(below(candidate, folder), item.str() + ": outside package");
                auto key = rel(candidate, root);
                selection.put(key, obj({{"kind", kind}, {"path", item}, {"symbols", symbols}}));
                if (!fs::exists(candidate)) {
                    inputs.put(key, V());
                    continue;
                }
            }
            auto file = inside(folder, path(name));
            if (kind == "libraries")
                library(file);
            else {
                record(file);
                if (kind == "headers" && !rules.contains(item))
                    headers.add(V::path(file));
                scan(folder, file, opts, kind == "units" && !cfg.get("libraries") ? headers : arr());
            }
        }
    }
    check(matched.size() == rules.size(), "unlisted native.select inputs");
}
V Review::inventory(V project) {
    visit(inside(root, path(project)));
    V result = obj({{"target", tool.at("target")},
                    {"clang", tool.at("clang")},
                    {"compiler", hash(read(compiler))},
                    {"version", tool.at("version")},
                    {"inputs", inputs},
                    {"selection", selection}});
    if (thin)
        result.put("thin_members", thin);
    return result;
}
void Review::verify(V project, V expected) {
    auto actual = inventory(project);
    for (string field : {"target", "version", "clang", "compiler"})
        check(actual.at(field) == expected.at(field), "inventory drift: " + field);
    auto old = expected.at("inputs");
    for (auto keys : {inputs, old})
        for (auto key : keys.items())
            check(inputs.contains(key) && old.contains(key) && inputs.at(key) == old.at(key),
                  "inventory drift: " + key.str());
    check(selection == expected.get("selection", obj()), "inventory drift: native.select");
    check(thin == expected.get("thin_members", obj()), "inventory drift: thin_members");
}
V Review::shipment(V config, V version) {
    auto recipe = local(root, config.str());
    delivery = document(recipe);
    auto project = delivery.at("project");
    check(delivery.size() == 3 && project.kind == V::String && project.text.find('/') == string::npos,
          "expected an application directory, assets and notices");
    auto app = local(root, project.text, true);
    visit(app, true);
    check(visited.count(package), "binding package not in the application graph");
    record(local(app, "meo.lock"));
    record(local(root, version.str()));
    V packages = obj(), files = arr(), readers = obj();
    for (auto &folder : visited) {
        auto cfg = toml(folder / "meo.toml");
        check(folder != app || cfg.at("package").at("kind") == "application",
              "expected a CLI delivery project");
        packages.put(folder.filename().string(),
                     obj({{"dependencies", arr(cfg.get("dependencies", obj()).items())},
                          {"native", cfg.get("native", obj())}}));
    }
    std::set<string> seen;
    for (auto name : inputs.items()) {
        if (name.text.find("@install/") == 0 || path(name).is_absolute())
            continue;
        check(packages.contains(name.text.substr(0, name.text.find('/'))),
              name.str() + ": outside delivered packages");
        local(root, name.str());
        check(seen.insert(portable(name.str())).second, "release input collision");
        files.add(name);
    }
    for (string field : {"assets", "notices"}) {
        auto names = delivery.at(field);
        check(names.kind == V::Array, "expected " + field + " array");
        for (auto name : names.items()) {
            auto parts = name.method("split", {"/"});
            check(
                seen.insert(portable(name.str())).second && parts.size() > 1 &&
                    packages.contains(parts.at(0)) &&
                    !arr({"src", "build", "meo.toml", "meo.lock"}).contains(parts.at(1).method("lower")),
                name.str() + ": release path collision or unrelated file");
            record(local(root, name.text));
            files.add(name);
        }
    }
    return obj({{"config", config},
                {"configuration", hash(read(recipe))},
                {"project", project},
                {"packages", packages},
                {"assets", delivery.at("assets")},
                {"notices", delivery.at("notices")},
                {"platform", tool.at("platform")},
                {"providers", providers(*this, readers)},
                {"readers", readers},
                {"members", thin},
                {"files", builtin("sorted", {files})}});
}
} // namespace bindgen
