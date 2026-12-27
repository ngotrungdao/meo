#include "release.hpp"

namespace bindgen {
namespace {
struct Mapping {
    char32_t code;
    int order;
    char32_t folded[4];
};
#include "paths.inc"
const Mapping *lookup(char32_t c) {
    auto i = std::lower_bound(std::begin(mappings), std::end(mappings), c,
                              [](const Mapping &m, char32_t key) { return m.code < key; });
    return i != std::end(mappings) && i->code == c ? i : nullptr;
}
int rank(char32_t c) {
    auto m = lookup(c);
    return m ? m->order : 0;
}
} // namespace
// Use decomposed keys to catch equivalent Unicode spellings on every host.
// Preserve the actual spelling and bytes in the inventory, image and ZIP.
string collision_key(const string &name) {
    std::u32string key;
    for (auto c : fs::u8path(name).u32string()) {
        auto m = lookup(c);
        if (c >= 0xac00 && c < 0xd7a4) {
            unsigned n = c - 0xac00;
            key += 0x1100 + n / 588;
            key += 0x1161 + n % 588 / 28;
            if (n % 28)
                key += 0x11a7 + n % 28;
        } else if (m) {
            for (auto value : m->folded)
                if (value)
                    key += value;
        } else
            key += c;
    }
    for (auto i = key.begin(); i != key.end();) {
        if (!rank(*i)) {
            ++i;
            continue;
        }
        auto start = i;
        while (i != key.end() && rank(*i))
            ++i;
        std::stable_sort(start, i, [](char32_t a, char32_t b) { return rank(a) < rank(b); });
    }
    return fs::path(key).u8string();
}
} // namespace bindgen
