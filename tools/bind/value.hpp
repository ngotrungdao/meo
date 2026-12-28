// Values shared by the offline binding rules. Containers have value keys and
// shared children so a rule can add fields to a row owned by its caller.
// Only the compiled rules construct containers. Input JSON is an acyclic tree.
#pragma once
#include <algorithm>
#include <cstdint>
#include <climits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <filesystem>
#include <utility>

namespace bindgen {
namespace fs = std::filesystem;
using std::string;
using std::vector;
using Integer = __int128;
struct V;
using List = vector<V>;
struct Table;
using Error = std::invalid_argument;
[[noreturn]] inline void fail(const string &why) { throw Error(why); }
inline void check(bool ok, const string &why) {
    if (!ok)
        fail(why);
}

struct V {
    string text;
    std::shared_ptr<Table> data;
    enum Kind { Null, Boolean, Number, String, Array, Tuple, Set, Object, Path } kind = Null;
    V() = default;
    V(const char *s) : text(s), kind(String) {}
    V(string s) : text(std::move(s)), kind(String) {}
    V(int i) : text(std::to_string(i)), kind(Number) {}
    V(size_t i) : text(std::to_string(i)), kind(Number) {}
    V(bool b) : text(b ? "True" : "False"), kind(Boolean) {}
    static V integer(Integer n);
    static V path(const fs::path &p) {
        V x(p.u8string());
        x.kind = Path;
        return x;
    }
    static V collection(Kind k);
    static V list(List values = {}, Kind k = Array);
    static V dict(std::initializer_list<std::pair<V, V>> items = {});
    string str() const;
    string repr() const;
    Integer num() const;
    int index() const;
    bool object() const { return kind == Object; }
    bool seq() const { return kind == Array || kind == Tuple || kind == Set; }
    explicit operator bool() const;
    size_t size() const;
    List items() const;
    bool contains(const V &key) const;
    V get(const V &key, V fallback) const;
    V get(const V &key) const { return get(key, V()); }
    V at(const V &key) const;
    V slice(V first, V last, int step) const;
    void put(const V &key, V value) const;
    V add(V value) const;
    V extend(const V &src) const;
    V update(const V &src) const;
    V method(const string &name, List args = {}) const;
    bool operator==(const V &rhs) const;
    bool operator!=(const V &rhs) const { return !(*this == rhs); }
    bool operator<(const V &rhs) const;
    bool operator>(const V &rhs) const { return rhs < *this; }
    bool operator<=(const V &rhs) const;
    bool operator>=(const V &rhs) const { return rhs <= *this; }
    V operator+(const V &rhs) const;
    V operator-(const V &rhs) const;
    V operator*(const V &rhs) const;
    V operator|(const V &rhs) const;
    V operator&(const V &rhs) const;
};
struct Table {
    inline static size_t live = 0;
    Table() { ++live; }
    ~Table() { --live; }
    Table(const Table &) = delete;
    List keys, values;
    std::map<string, size_t> positions;
};
inline V arr(List items = {}) { return V::list(std::move(items)); }
inline V obj(std::initializer_list<std::pair<V, V>> fields = {}) { return V::dict(fields); }
V builtin(const string &name, List a);
V pattern(const string &name, List a);
V parse(const string &data);
string json(const V &v, bool pretty = true);
string hash(const string &data);
string read(const fs::path &p, size_t limit = 64 * 1024 * 1024);
void write(const fs::path &p, const string &data);
struct Temporary {
    fs::path path;
    explicit Temporary(fs::path parent = fs::temp_directory_path());
    ~Temporary();
    Temporary(const Temporary &) = delete;
    Temporary &operator=(const Temporary &) = delete;
};
void replace_file(const fs::path &from, const fs::path &to);
void checkpoint();
bool cleanup_failed();
fs::path executable(const fs::path &arg);
V run(const V &cwd, const V &args, const V &input = {}, bool capture = true);
V clang(const V &tool, const V &args, const V &input = {});
V template_text(const V &name);
V types(const V &tool, const V &flags, const V &functions, const V &records, const V &enums);
V layouts(const V &tool, const V &flags, const V &sources);
V locations(const V &tool, const V &entry, const V &roots);
V macros(V sources, V flags, V requested);
V identify(V sources, const V &path);
V missing(V sources, V names, V macros);
V constants(V tool, V path, V flags, V names);
V r_discover(V, V, V, V, V, V, V);
V r_point(V, V, V);
V r_describe(V);
V r_type_nodes(V);
V r_where(V);
V r_final_declarations(V);
V r_draft_decisions(V);
V r_preview(V, V);
V r_expand(V, V);
V r_render(V, V, V, V);
V r_support_header(V, V);
V r_changes(V, V);
V r_reviewed_calls(V, V);
V r_render_calls(V);
V r_wrapper(V, V, V, V, V, V, V, V, V, V, V);
V r_construct(V, V, V, V, V, V, V, V);
inline V shift(V a, V b, bool power) {
    if (power)
        check(a == 2, "unsupported power");
    check(b.num() >= 0 && b.num() <= 64, "unsupported shift");
    return V::integer((power ? 1 : a.num()) << b.index());
}
inline V bisect_right(V list, V value) {
    const auto &starts = list.data->values;
    return size_t(std::upper_bound(starts.begin(), starts.end(), value) - starts.begin());
}
V substitute(const V &, const V &);
V fragments(const V &);
V toml(const fs::path &file);
// Only immutable built-in facts live for the duration of a CLI invocation.
struct Rules {
    Rules();
    Rules(const Rules &) = delete;
    ~Rules();
};
} // namespace bindgen
