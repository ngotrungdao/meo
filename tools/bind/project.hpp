#pragma once
#include "value.hpp"

namespace bindgen {
inline string id(const V &document) { return hash(json(document, false)); }
inline fs::path path(const V &value) { return fs::u8path(value.str()); }
inline string rel(const fs::path &file, const fs::path &root) {
    return file.lexically_relative(root).generic_u8string();
}
inline bool below(const fs::path &file, const fs::path &root) {
    auto name = file.lexically_relative(root);
    return !name.empty() && *name.begin() != "..";
}
fs::path inside(const fs::path &root, const fs::path &name);
V document(const fs::path &name);
void publish(const fs::path &file, const string &data);
void watch_signals();
struct Review {
    fs::path compiler, home, root, package;
    V tool, options, inputs = obj(), libraries = V::collection(V::Set), selection = obj(), thin = obj();
    V native, flags, delivery;
    std::set<fs::path> visited;
    explicit Review(V options);
    void record(fs::path file);
    V settings(const fs::path &folder, V config);
    void scan(const fs::path &folder, const fs::path &file, V options, V includes, bool header = false);
    fs::path header(V name);
    void provider_units();
    V inspect(V name, V constants, V roots, V requested, V version, V delivery);
    V replay(const V &report, V name);
    V decisions(V report, V choices);
    V validate(V name, V approved);
    V verify_constants(V name, V report);
    void visit(const fs::path &folder, bool shipping = false);
    V inventory(V project);
    void library(const fs::path &file);
    void commit(V name, V approved, fs::path destination);
    V shipment(V config, V version);
    V seal(const fs::path &image, V approved);
    void verify_release(const fs::path &image, V digest);
    void stage(V project, const fs::path &folder, V pin);
    void execute();
    void verify(V project, V expected);
};
} // namespace bindgen
