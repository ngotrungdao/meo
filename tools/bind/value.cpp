#include "value.hpp"
#include <cctype>
#include <sstream>
#include <regex>

namespace bindgen {
V V::integer(Integer i) {
    bool negative = i < 0;
    string s;
    do {
        int d = int(i % 10);
        s += char('0' + std::abs(d));
        i /= 10;
    } while (i);
    std::reverse(s.begin(), s.end());
    if (negative)
        s.insert(0, "-");
    V r(s);
    r.kind = Number;
    return r;
}
static V number(Integer i) { return V::integer(i); }
Integer V::num() const {
    check(kind == Number || kind == Boolean, "expected integer, got " + text);
    if (kind == Boolean)
        return text == "True";
    check(!text.empty() && text != "-", "invalid integer");
    bool neg = text.front() == '-';
    Integer r = 0;
    for (size_t i = neg; i < text.size(); ++i) {
        check(text[i] >= '0' && text[i] <= '9' && r <= (Integer(1) << 100),
              "invalid or oversized integer");
        r = r * 10 + text[i] - '0';
    }
    return neg ? -r : r;
}
int V::index() const {
    auto n = num();
    check(n >= INT_MIN && n <= INT_MAX, "index outside supported range");
    return int(n);
}
V V::collection(Kind k) {
    V v;
    v.kind = k;
    v.data = std::make_shared<Table>();
    return v;
}
V V::list(List values, Kind k) {
    auto v = collection(k);
    if (k == Set)
        for (auto &item : values)
            v.add(item);
    else
        v.data->values = std::move(values);
    return v;
}
V V::dict(std::initializer_list<std::pair<V, V>> items) {
    auto v = collection(Object);
    for (const auto &item : items)
        v.put(item.first, item.second);
    return v;
}
string V::str() const {
    if (kind == Null)
        return "None";
    if (!data)
        return text;
    string s = object() || kind == Set ? "{" : kind == Tuple ? "(" : "[";
    for (size_t i = 0; i < size(); ++i) {
        if (i)
            s += ", ";
        if (object())
            s += data->keys[i].repr() + ": ";
        s += data->values[i].repr();
    }
    return s + (s[0] == '{' ? "}" : s[0] == '(' ? ")" : "]");
}
string V::repr() const {
    if (kind != String)
        return str();
    string s = "'";
    for (char c : text) {
        if (c == '\'' || c == '\\')
            s += '\\';
        if (c == '\n')
            s += "\\n";
        else if (c == '\t')
            s += "\\t";
        else if (c == '\r')
            s += "\\r";
        else
            s += c;
    }
    return s + "'";
}
V::operator bool() const {
    if (kind == Null)
        return false;
    if (kind == Number || kind == Boolean)
        return num() != 0;
    return size() != 0;
}
size_t V::size() const {
    check(data || kind == String || kind == Path, "expected collection or string");
    return data ? data->values.size() : text.size();
}
List V::items() const {
    if (object())
        return data->keys;
    if (seq())
        return data->values;
    check(kind == String, "expected iterable");
    List result;
    for (char c : text)
        result.emplace_back(string(1, c));
    return result;
}
static string token(const V &v) { return char('0' + int(v.kind)) + v.str(); }
bool V::contains(const V &key) const {
    if (kind == String)
        return text.find(key.str()) != string::npos;
    if (object() || kind == Set)
        return data->positions.count(token(key));
    check(seq(), "expected container for membership");
    auto &a = data->values;
    return std::find(a.begin(), a.end(), key) != a.end();
}
V V::get(const V &key, V fallback) const {
    check(object(), "expected object for " + key.str());
    auto it = data->positions.find(token(key));
    return it == data->positions.end() ? fallback : data->values[it->second];
}
static size_t position(const V &k, size_t n) {
    auto index = k.num();
    if (index < 0)
        index += n;
    check(index >= 0 && index < n, "index out of bounds");
    return size_t(index);
}
V V::at(const V &key) const {
    if (object()) {
        auto it = data->positions.find(token(key));
        if (it == data->positions.end())
            fail("missing field " + key.str());
        return data->values[it->second];
    }
    if (key.kind != Number)
        fail("unexpected key " + key.str() + " on " + repr().substr(0, 200));
    size_t i = position(key, size());
    return data ? data->values[i] : V(text.substr(i, 1));
}
V V::slice(V first, V last, int step) const {
    check(step > 0 && size() <= INT_MAX, "unsupported slice");
    auto n = int(size());
    auto bound = [n](V i, int fallback) {
        if (i.kind == Null)
            return fallback;
        int b = i.index();
        return b < 0 ? std::max(0, n + b) : std::min(n, b);
    };
    int a = bound(first, 0), b = std::max(a, bound(last, n));
    if (kind == String && step == 1)
        return text.substr(a, b - a);
    auto out = collection(kind);
    for (; a < b; a += step)
        out.add(at(a));
    return out;
}
void V::put(const V &key, V value) const {
    if (kind == Array) {
        data->values[position(key, size())] = std::move(value);
        return;
    }
    check(object(), "expected object to assign " + key.str());
    auto result = data->positions.emplace(token(key), size());
    if (result.second) {
        data->keys.push_back(key);
        data->values.push_back(std::move(value));
    } else
        data->values[result.first->second] = std::move(value);
}
V V::add(V value) const {
    check(seq(), "expected sequence");
    if (kind != Set || data->positions.emplace(token(value), size()).second)
        data->values.push_back(std::move(value));
    return *this;
}
V V::extend(const V &src) const {
    for (auto &x : src.items())
        add(x);
    return *this;
}
V V::update(const V &src) const {
    if (kind == Set)
        return extend(src);
    if (src.object()) {
        for (auto &k : src.data->keys)
            put(k, src.at(k));
    } else
        for (auto &p : src.items())
            put(p.at(0), p.at(1));
    return *this;
}
bool V::operator==(const V &r) const {
    if (kind != r.kind)
        return false;
    if (!data)
        return text == r.text;
    if (size() != r.size())
        return false;
    if (kind == Set)
        return *this <= r;
    if (object()) {
        for (const auto &k : data->keys)
            if (!r.contains(k) || at(k) != r.at(k))
                return false;
        return true;
    }
    return data->values == r.data->values;
}
bool V::operator<(const V &r) const {
    if (kind == Number)
        return num() < r.num();
    check(kind == r.kind, "incomparable types");
    return data ? data->values < r.data->values : text < r.text;
}
bool V::operator<=(const V &r) const {
    if (kind == Set) {
        for (auto &k : data->values)
            if (!r.contains(k))
                return false;
        return true;
    }
    return *this == r || *this < r;
}
V V::operator+(const V &r) const {
    if (seq())
        return list(items(), kind).extend(r);
    if (kind == String && r.kind == String)
        return text + r.text;
    return number(num() + r.num());
}
V V::operator-(const V &r) const {
    if (!data)
        return number(num() - r.num());
    auto ret = collection(Set);
    for (auto &key : items())
        if (!r.contains(key))
            ret.add(key);
    return ret;
}
V V::operator|(const V &r) const {
    if (object())
        return dict().update(*this).update(r);
    return collection(Set).extend(*this).extend(r);
}
V V::operator&(const V &r) const {
    if (kind == Number)
        return number(num() & r.num());
    auto ret = collection(Set);
    for (auto &k : items())
        if (r.contains(k))
            ret.add(k);
    return ret;
}
V V::operator*(const V &r) const {
    if (kind == String || seq()) {
        int times = r.index();
        check(times <= 1000000 && (times < 1 || size() <= size_t(64000000 / times)),
              "repetition too large");
        V result = seq() ? list() : V("");
        for (int i = 0; i < times; ++i) {
            if (seq())
                result.extend(*this);
            else
                result.text += text;
        }
        return result;
    }
    Integer n;
    if (__builtin_mul_overflow(num(), r.num(), &n))
        fail("integer product out of bounds");
    return number(n);
}
V V::method(const string &op, List a) const {
    if (op == "as_posix")
        return fs::u8path(text).generic_u8string();
    if (op == "relative_to")
        return V::path(fs::u8path(text).lexically_relative(fs::u8path(a.at(0).text)));
    if (op == "count") {
        size_t n = 0;
        for (auto &item : items())
            n += item == a[0];
        return n;
    }
    if (op == "keys")
        return list(items(), Set);
    if (op == "values") {
        check(object(), "expected object");
        return list(data->values);
    }
    if (op == "items") {
        check(object(), "expected object");
        V out = arr();
        for (size_t i = 0; i < size(); ++i)
            out.add(list({data->keys[i], data->values[i]}, Tuple));
        return out;
    }
    if (op == "get")
        return get(a.at(0), a.size() > 1 ? a[1] : V());
    if (op == "setdefault") {
        if (!contains(a[0]))
            put(a[0], a.at(1));
        return at(a[0]);
    }
    if (op == "pop") {
        check(object() || kind == Array, "expected mutable collection");
        if (object() && !contains(a.at(0)) && a.size() > 1)
            return a[1];
        auto key = a.empty() ? V(-1) : a[0];
        auto result = at(key);
        if (object()) {
            auto copy = dict();
            for (auto &k : items())
                if (k != key)
                    copy.put(k, at(k));
            *data = std::move(*copy.data);
        } else
            data->values.erase(data->values.begin() + position(key, size()));
        return result;
    }
    if (op == "add" || op == "append")
        return add(a.at(0));
    if (op == "update")
        return update(a.at(0));
    if (op == "extend")
        return extend(a.at(0));
    if (op == "insert") {
        check(seq() && a[0].index() == 0, "unsupported insert");
        data->values.insert(data->values.begin(), a[1]);
        return {};
    }
    if (op == "intersection")
        return *this & a.at(0);
    if (op == "index") {
        auto values = items();
        for (size_t i = 0; i < values.size(); ++i)
            if (values[i] == a[0])
                return i;
        fail("missing item " + a[0].str());
    }
    if (op == "encode" || op == "decode")
        return *this;
    if (op == "groups")
        return slice(1, V(), 1);
    if (op == "fullmatch")
        return pattern(op, {*this, a.at(0)});
    check(kind == String, "expected string for " + op);
    if (op == "join") {
        string out;
        bool first = true;
        for (auto &item : a.at(0).items()) {
            if (!first)
                out += text;
            first = false;
            out += item.str();
        }
        return out;
    }
    if (op == "partition") {
        size_t i = text.find(a[0].text);
        return i == string::npos ? list({text, "", ""})
                                 : list({text.substr(0, i), a[0], text.substr(i + a[0].text.size())});
    }
    if (op == "isalpha")
        return !text.empty() &&
               std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isalpha(c); });
    if (op == "startswith" || op == "endswith") {
        for (auto &s : a[0].seq() ? a[0].items() : List{a[0]}) {
            if (text.size() >= s.text.size() &&
                text.compare(op == "startswith" ? 0 : text.size() - s.text.size(), s.text.size(),
                             s.text) == 0)
                return true;
        }
        return false;
    }
    if (op == "lower" || op == "upper" || op == "capitalize") {
        string s = text;
        for (size_t i = 0; i < s.size(); ++i) {
            unsigned char c = s[i];
            s[i] = char(op == "upper" || (op == "capitalize" && !i) ? std::toupper(c) : std::tolower(c));
        }
        return s;
    }
    if (op == "removeprefix")
        return text.find(a[0].text) == 0 ? text.substr(a[0].text.size()) : text;
    if (op == "strip" || op == "rstrip") {
        string chars = a.empty() ? " \r\n\t" : a[0].str();
        size_t i = op == "strip" ? text.find_first_not_of(chars) : 0;
        return i == string::npos ? string() : text.substr(i, text.find_last_not_of(chars) + 1 - i);
    }
    if (op == "replace") {
        string s = text;
        check(!a[0].text.empty(), "empty replacement key");
        size_t i = 0;
        while ((i = s.find(a[0].text, i)) != string::npos) {
            s.replace(i, a[0].text.size(), a[1].text);
            i += a[1].text.size();
        }
        return s;
    }
    if (op == "split" || op == "splitlines") {
        V out = arr();
        if (a.empty() && op == "split") {
            std::istringstream in(text);
            for (string part; in >> part;)
                out.add(part);
        } else {
            string sep = op == "splitlines" ? "\n" : a.at(0).str();
            check(!sep.empty(), "empty separator");
            size_t start = 0, pos;
            while ((a.size() < 2 || out.size() < size_t(a[1].index())) &&
                   (pos = text.find(sep, start)) != string::npos) {
                out.add(text.substr(start, pos - start));
                start = pos + sep.size();
            }
            if (op != "splitlines" || start < text.size())
                out.add(text.substr(start));
        }
        return out;
    }
    fail("unsupported rule operation: " + op);
}
V builtin(const string &name, List a) {
    V x = a.empty() ? V() : a[0];
    if (name == "any" || name == "all") {
        for (auto &item : x.items())
            if (bool(item) == (name == "any"))
                return name == "any";
        return name == "all";
    }
    if (name == "str")
        return x.str();
    if (name == "int") {
        if (x.kind == V::String) {
            x.kind = V::Number;
            check(!x.text.empty(), "missing number");
        }
        return number(x.num());
    }
    if (name == "bool")
        return bool(x);
    if (name == "type")
        return int(x.kind);
    if (name == "len")
        return x.size();
    if (name == "dict")
        return a.empty() ? obj() : obj().update(x);
    if (name == "set")
        return V::list(a.empty() ? List() : x.items(), V::Set);
    if (name == "list")
        return a.empty() ? arr() : arr(x.items());
    if (name == "abs")
        return x.num() < 0 ? number(-x.num()) : x;
    if (name == "next") {
        if (x.size())
            return x.items()[0];
        if (a.size() > 1)
            return a[1];
        fail("empty iteration");
    }
    if (name == "iter")
        return x;
    if (name == "reversed" || name == "sorted") {
        auto values = x.items();
        if (name == "sorted")
            std::sort(values.begin(), values.end());
        else
            std::reverse(values.begin(), values.end());
        return arr(std::move(values));
    }
    if (name == "enumerate") {
        V result = arr();
        int i = a.size() > 1 ? a[1].index() : 0;
        for (auto &v : x.items())
            result.add(arr({i++, v}));
        return result;
    }
    if (name == "zip") {
        List columns;
        size_t count = SIZE_MAX;
        for (auto &v : a) {
            columns.push_back(arr(v.items()));
            count = std::min(count, columns.back().size());
        }
        V result = arr();
        for (size_t i = 0; i < count && !columns.empty(); ++i) {
            V row = arr();
            for (auto &column : columns)
                row.add(column.at(i));
            result.add(row);
        }
        return result;
    }
    if (name == "range") {
        int start = a.size() > 1 ? x.index() : 0, end = a.back().index();
        check(int64_t(end) - start <= 1000000, "iteration limit");
        V result = arr();
        for (int i = start; i < end; ++i)
            result.add(i);
        return result;
    }
    fail("unsupported built-in " + name);
}
V pattern(const string &op, List args) {
    if (op == "compile")
        return args[0];
    if (args[1].kind != V::String)
        return false;
    auto &input = args[1].text;
    check(input.size() <= 4096, "oversized token");
    std::regex expression(args[0].text);
    std::smatch match;
    if (op == "fullmatch")
        return std::regex_match(input, expression);
    if (!std::regex_search(input, match, expression))
        return V();
    V out = arr();
    for (auto &group : match)
        out.add(group.str());
    return out;
}
} // namespace bindgen
