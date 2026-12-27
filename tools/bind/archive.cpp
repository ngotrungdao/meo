// Inspect ar inputs without extracting them or loading provider code.
// The ordinary driver remains authoritative for targets and linking.
#include "release.hpp"
#include <charconv>
#include <string_view>

namespace bindgen {
namespace {
using Bytes = std::string_view;
size_t decimal(Bytes bytes) {
    size_t out = 0;
    auto end = bytes.data() + bytes.size();
    auto result = std::from_chars(bytes.data(), end, out);
    check(result.ec == std::errc{} && result.ptr == end, "invalid archive number");
    return out;
}
using Claims = std::multiset<string>;
using Index = std::map<size_t, Claims>;
Index index_table(string kind, Bytes data) {
    bool bsd = kind.find("__.SYMDEF") == 0;
    check(bsd || kind == "/" || kind == "/SYM64/", "missing or unsupported archive index");
    size_t width = kind.find("64") == string::npos ? 4 : 8;
    auto number = [&](size_t pos) {
        check(pos <= data.size() && data.size() - pos >= width, "truncated archive index");
        size_t result = 0;
        for (size_t i = 0; i < width; ++i)
            result = (result << 8) | (unsigned char)data[pos + (bsd ? width - 1 - i : i)];
        return result;
    };
    auto n = number(0), stride = width * (bsd ? 2 : 1), count = bsd ? n / stride : n;
    check(count && count <= 8192 && (!bsd || n % stride == 0), "invalid archive index count");
    size_t start = width + count * stride + (bsd ? width : 0), limit = data.size();
    check(start <= limit, "invalid archive index size");
    if (bsd) {
        size_t used = number(start - width);
        check(used <= limit - start, "invalid archive index size");
        limit = start + used;
    }
    Index index;
    std::map<size_t, string> names;
    std::set<string> unique;
    size_t cursor = start;
    for (size_t i = 0; i < count; ++i) {
        auto end = data.find('\0', cursor);
        check(end < limit && end > cursor && end - cursor <= 4096, "invalid archive index symbol");
        string name(data.substr(cursor, end - cursor));
        check(unique.insert(name).second, "duplicate archive index definition");
        names[cursor - start] = name;
        cursor = end + 1;
    }
    string previous;
    for (size_t i = 0; i < count; ++i) {
        size_t entry = width + stride * i;
        auto it = bsd ? names.find(number(entry)) : names.begin();
        check(it != names.end() && (kind.find(" SORTED") == string::npos || previous < it->second),
              "invalid BSD archive index symbol reference or order");
        previous = it->second;
        index[number(entry + (bsd ? width : 0))].insert(previous);
        names.erase(it);
    }
    return index;
}
struct Capture {
    Review &tool;
    bool shipping;
    V order = arr();
    std::map<fs::path, string> cache;
    size_t budget = 64 * 1024 * 1024, count = 0, claims = 0;
    Claims walk(const fs::path &file, Bytes data, size_t depth, size_t selection = 0,
                size_t expected = 0) {
        check(depth <= 16, "archive nesting limit");
        bool thin = data.substr(0, 8) == "!<thin>\n";
        check(thin || data.substr(0, 8) == "!<arch>\n",
              "expected indexed native archive, no bitcode or LTO");
        std::map<size_t, string> paths;
        std::set<std::pair<string, size_t>> used;
        Index index;
        Claims result;
        bool found = false;
        for (size_t pos = 8; pos < data.size();) {
            size_t at = pos;
            check(data.size() - pos >= 60 && data.substr(pos + 58, 2) == "\x60\n",
                  "invalid archive member header");
            string label = V(string(data.substr(pos, 16))).method("strip").text;
            size_t size = decimal(V(string(data.substr(pos + 48, 10))).method("strip").text);
            pos += 60;
            check(size != 0, "invalid archive member size");
            Bytes payload;
            if (!thin || at == 8 || label == "//") {
                check(size <= data.size() - pos, "truncated archive member");
                payload = data.substr(pos, size);
                pos += size;
                if (pos & 1) {
                    check(pos < data.size() && (data[pos] == '\n' || !data[pos]),
                          "invalid archive padding");
                    ++pos;
                }
                if (label.find("#1/") == 0) {
                    auto len = decimal(label.substr(3));
                    check(len > 0 && len < size, "invalid BSD archive member");
                    label = string(payload.substr(0, len));
                    while (!label.empty() && !label.back())
                        label.pop_back();
                    payload.remove_prefix(len);
                }
            }
            if (at == 8) {
                index = index_table(label, payload);
                continue;
            }
            if (label == "//") {
                for (size_t i = 0; i + 1 < payload.size();) {
                    auto end = payload.find("/\n", i);
                    check(end != Bytes::npos && end > i && end - i < 4096 && paths.size() < 4096,
                          "invalid thin archive name table");
                    paths[i] = string(payload.substr(i, end - i));
                    portable(paths[i]);
                    i = end + 2;
                }
                continue;
            }
            size_t offset = 0;
            if (label.find('/') == 0) {
                auto colon = label.find(':');
                auto key = decimal(label.substr(1, colon - 1));
                check(paths.count(key), "invalid thin member reference or size");
                if (colon != string::npos) {
                    offset = decimal(label.substr(colon + 1));
                    check(thin && offset >= 8, "invalid nested archive offset");
                }
                label = paths.at(key);
            } else {
                check(!thin, "invalid thin member reference or size");
                if (!label.empty() && label.back() == '/')
                    label.pop_back();
            }
            check(!label.empty() && used.emplace(label, offset).second, "duplicate archive member");
            auto symbols = index[at];
            index.erase(at);
            claims += symbols.size();
            check(++count <= 4096 && claims <= 8192, "archive traversal budget exceeded");
            if (selection && at != selection)
                continue;
            found = true;
            check(!selection || payload.size() == expected, "nested archive offset or size mismatch");
            result.insert(symbols.begin(), symbols.end());
            fs::path current = file;
            if (thin) {
                try {
                    current = local(file.parent_path(), label);
                } catch (const Error &error) {
                    fail(label + ": expected a regular thin member, check for linked thin input: " +
                         error.what());
                }
                check(fs::hard_link_count(current) == 1, "expected regular thin member with one link");
                if (!cache.count(current)) {
                    check(!tool.inputs.contains(rel(current, tool.root)),
                          "duplicate thin member " + label);
                    auto &body = cache[current];
                    body = read(current, budget);
                    budget -= body.size();
                    tool.inputs.put(rel(current, tool.root), hash(body));
                } else
                    check(offset != 0, "duplicate thin member");
                order.add(rel(current, tool.root));
                payload = cache.at(current);
                check(offset ? payload.substr(0, 8) == "!<arch>\n" : payload.size() == size,
                      "thin member size changed");
            }
            if (payload.substr(0, 8) == "!<arch>\n" || payload.substr(0, 8) == "!<thin>\n") {
                check(thin || payload.substr(0, 8) != "!<thin>\n",
                      "embedded thin archive lacks a directory");
                try {
                    check(symbols == walk(current, payload, depth + 1, offset, size),
                          "nested archive index mismatch");
                } catch (const Error &error) {
                    fail(label + ": invalid nested archive: " + error.what());
                }
            } else if (shipping) {
                check(payload.substr(0, 4) != "BC\xc0\xde" && payload.substr(0, 4) != "\xde\xc0\x17\x0b",
                      label + ": prepare bitcode offline, direct LTO is unsupported");
            }
        }
        check(found && index.empty(), "invalid archive index offset or unused thin member path");
        return result;
    }
};
} // namespace
void archive_inputs(Review &review, const fs::path &file, bool shipping) {
    if (file.extension() != ".a")
        return;
    string bytes = read(file);
    bool thin = bytes.find("!<thin>\n") == 0;
    if (!thin && !shipping)
        return;
    auto key = rel(file, review.root);
    check(hash(bytes) == review.inputs.at(key).text, key + ": archive changed during capture");
    try {
        if (thin)
            check(fs::hard_link_count(file) == 1, "expected thin archive with one link");
        Capture capture{review, shipping};
        capture.budget -= bytes.size();
        capture.walk(file, bytes, 0);
        if (thin)
            review.thin.put(key, capture.order);
    } catch (const Error &error) {
        fail(key + (thin ? ": invalid thin archive: " : ": ") + error.what());
    }
}
} // namespace bindgen
