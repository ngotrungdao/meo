#include "value.hpp"
#include <fstream>
#include <regex>
#include <sstream>
extern "C" {
#include "json.h"
#include "tomlc17.h"
}
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
extern "C" unsigned char *SHA256(const unsigned char *, size_t, unsigned char *);
#endif

namespace bindgen {
string hash(const string &s) {
    unsigned char bytes[32];
    auto p = reinterpret_cast<const unsigned char *>(s.data());
#ifdef _WIN32
    BCRYPT_ALG_HANDLE provider = nullptr;
    if (s.size() > UINT_MAX ||
        BCryptOpenAlgorithmProvider(&provider, BCRYPT_SHA256_ALGORITHM, nullptr, 0))
        fail("cannot open SHA-256 provider");
    BCRYPT_HASH_HANDLE state = nullptr;
    bool ok = !BCryptCreateHash(provider, &state, nullptr, 0, nullptr, 0, 0) &&
              !BCryptHashData(state, const_cast<unsigned char *>(p), ULONG(s.size()), 0) &&
              !BCryptFinishHash(state, bytes, 32, 0);
    if (state && BCryptDestroyHash(state))
        ok = false;
    if (BCryptCloseAlgorithmProvider(provider, 0))
        ok = false;
    check(ok, "SHA-256 failed");
#elif defined(__APPLE__)
    check(s.size() <= UINT_MAX && CC_SHA256(p, CC_LONG(s.size()), bytes), "SHA-256 failed");
#else
    check(SHA256(p, s.size(), bytes), "SHA-256 failed");
#endif
    string out;
    for (unsigned char byte : bytes) {
        out += "0123456789abcdef"[byte >> 4];
        out += "0123456789abcdef"[byte & 15];
    }
    return out;
}

string read(const fs::path &p, size_t limit) {
    auto size = fs::file_size(p);
    check(size <= limit, p.u8string() + ": input exceeds size limit");
    string text(size, '\0');
    std::ifstream in(p, std::ios::binary);
    check(bool(in.read(text.data(), size)) && in.peek() == EOF, p.u8string() + ": could not read file");
    return text;
}
void write(const fs::path &p, const string &data) {
    std::ofstream out(p, std::ios::binary);
    out.write(data.data(), data.size());
    out.close();
    check(bool(out), p.u8string() + ": cannot write file");
}

static V convert(const MeoJson *v) {
    switch (v->kind) {
    case MEO_JSON_NULL:
        return V();
    case MEO_JSON_BOOL:
        return bool(v->u.boolean);
    case MEO_JSON_NUMBER: {
        V n(v->u.text);
        n.kind = V::Number;
        n.num();
        return n;
    }
    case MEO_JSON_STRING:
        return v->u.text;
    case MEO_JSON_OBJECT: {
        auto o = obj();
        for (size_t i = 0; i < v->u.object.count; ++i) {
            string key = v->u.object.keys[i];
            if (o.contains(key))
                fail("duplicate field " + key);
            o.put(key, convert(v->u.object.values[i]));
        }
        return o;
    }
    case MEO_JSON_ARRAY: {
        auto a = arr();
        for (size_t i = 0; i < v->u.array.count; ++i)
            a.add(convert(v->u.array.items[i]));
        return a;
    }
    }
    fail("unexpected JSON kind");
}
V parse(const string &s) {
    char error[256] = {};
    std::unique_ptr<MeoJson, decltype(&meo_json_free)> value(
        meo_json_parse(s.data(), s.size(), error, sizeof(error)), meo_json_free);
    if (!value)
        fail(string("invalid JSON: ") + error);
    return convert(value.get());
}

static void quoted(string &out, const string &text) {
    auto utf16 = [&](unsigned code) {
        out += "\\u";
        for (int n = 12; n >= 0; n -= 4)
            out += "0123456789abcdef"[(code >> n) & 15];
    };
    out += '"';
    for (size_t i = 0; i < text.size(); ++i) {
        unsigned char c = text[i];
        switch (c) {
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\\':
        case '"':
            out += '\\';
            out += c;
            break;
        default:
            if (c >= 32 && c < 127) {
                out += c;
                break;
            }
            unsigned n = c < 128 ? 0 : c < 224 ? 1 : c < 240 ? 2 : 3;
            unsigned code = c & (n == 0 ? 127 : 127 >> (n + 1));
            while (n--) {
                check(++i < text.size() && (text[i] & 192) == 128, "invalid UTF-8");
                code = code * 64 + (text[i] & 63);
            }
            if (code > 65535) {
                code -= 65536;
                utf16(0xd800 + (code >> 10));
                code = 0xdc00 + (code & 1023);
            }
            utf16(code);
        }
    }
    out += '"';
}
static void format(string &out, const V &v, int d, bool pretty) {
    check(d <= 100, "JSON nesting limit");
    if (v.kind == V::Null)
        out += "null";
    else if (v.kind == V::Boolean)
        out += (v ? "true" : "false");
    else if (v.kind == V::Number)
        out += v.text;
    else if (!v.data)
        quoted(out, v.text);
    else {
        auto newline = [&](int k) {
            if (pretty) {
                out += '\n';
                out.append(2 * k, ' ');
            }
        };
        out += v.object() ? '{' : '[';
        List keys;
        if (v.object()) {
            keys = v.items();
            std::sort(keys.begin(), keys.end());
        }
        for (size_t i = 0; i < v.size(); ++i) {
            if (i)
                out += ',';
            newline(d + 1);
            if (v.object()) {
                quoted(out, keys[i].str());
                out += pretty ? ": " : ":";
                format(out, v.at(keys[i]), d + 1, pretty);
            } else
                format(out, v.data->values[i], d + 1, pretty);
        }
        if (v.size())
            newline(d);
        out += v.object() ? '}' : ']';
    }
}
string json(const V &v, bool pretty) {
    string out;
    format(out, v, 0, pretty);
    if (pretty)
        out += '\n';
    return out;
}

static V from_toml(toml_datum_t d) {
    if (d.type == TOML_STRING)
        return string(d.u.str.ptr, d.u.str.len);
    if (d.type == TOML_INT64)
        return V::integer(d.u.int64);
    if (d.type == TOML_BOOLEAN)
        return bool(d.u.boolean);
    if (d.type == TOML_ARRAY) {
        auto a = arr();
        for (int i = 0; i < d.u.arr.size; ++i)
            a.add(from_toml(d.u.arr.elem[i]));
        return a;
    }
    if (d.type == TOML_TABLE) {
        auto o = obj();
        for (int i = 0; i < d.u.tab.size; ++i)
            o.put(d.u.tab.key[i], from_toml(d.u.tab.value[i]));
        return o;
    }
    fail("unsupported manifest value");
}
V toml(const fs::path &file) {
    auto s = read(file, 1024 * 1024);
    struct Parsed {
        toml_result_t t;
        ~Parsed() { toml_free(t); }
    } parsed{toml_parse(s.c_str(), int(s.size()))};
    check(parsed.t.ok, file.u8string() + ": " + (parsed.t.ok ? "" : parsed.t.errmsg));
    return from_toml(parsed.t.toptab);
}

V substitute(const V &source, const V &names) {
    string out;
    const auto &text = source.text;
    for (size_t i = 0; i < text.size();) {
        size_t j = i;
        while (j < text.size() && (std::isalnum((unsigned char)text[j]) || text[j] == '_'))
            ++j;
        if (i == j) {
            out += text[i++];
            continue;
        }
        auto k = text.substr(i, j - i);
        out += names.get(k, k).str();
        i = j;
    }
    return out;
}
V fragments(const V &source) {
    const auto &s = source.text;
    V out = arr();
    size_t start = 0, pos;
    const string prefix = "/* @fragment ";
    while ((pos = s.find(prefix, start)) != string::npos) {
        out.add(s.substr(start, pos - start));
        pos += prefix.size();
        size_t end = s.find(" */\n", pos);
        check(end != string::npos, "invalid template fragment");
        out.add(s.substr(pos, end - pos));
        start = end + 4;
    }
    return out.add(s.substr(start));
}
} // namespace bindgen
