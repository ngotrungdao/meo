#include "release.hpp"

namespace bindgen {
static const string format = "meo-native-release-1";
static void reject_paths(const string &bytes, const List &forbidden, const string &name) {
    for (const V &path : forbidden)
        check(bytes.find(path.text) == string::npos, name + ": embedded author path");
}
static V contents(const fs::path &image, const List &forbidden = {}) {
    V files = obj(), empty = arr();
    std::set<string> seen;
    for (auto &item : fs::recursive_directory_iterator(image)) {
        auto name = rel(item.path(), image);
        check(seen.insert(portable(name)).second, name + ": release path collision");
        auto file = local(image, name, item.is_directory());
        if (item.is_directory()) {
            if (fs::is_empty(file))
                empty.add(name);
        } else if (name != "receipt.json") {
            string bytes = read(file);
            reject_paths(bytes, forbidden, name);
            files.put(name, hash(bytes));
        }
    }
    return obj({{"files", files}, {"empty", builtin("sorted", {empty})}});
}
void Review::verify_release(const fs::path &image, V digest) {
    auto file = local(image, "receipt.json");
    check(digest == hash(read(file)), "release receipt does not match the trusted SHA-256");
    auto receipt = document(file);
    check(receipt.at("format") == format && receipt.at("target") == tool.at("target") &&
              receipt.at("configuration").at("platform") == tool.at("platform"),
          "incompatible release target");
    auto actual = contents(image), expected = receipt.at("files"), files = actual.at("files");
    for (auto source : {files, expected})
        for (auto name : source.items())
            check(files.get(name) == expected.get(name),
                  name.str() + ": release file missing, added or changed");
    check(actual.at("empty") == receipt.at("empty"), "release directory changed");
}

// Classic stored ZIP with a fixed DOS date and Unix modes. No zlib or
// extraction utility is required to publish a release.
static void le(string &s, uint32_t word, int count = 4) {
    while (count--) {
        s += char(word & 255);
        word >>= 8;
    }
}
static uint32_t checksum(const string &data) {
    uint32_t crc = ~0u;
    for (unsigned char c : data) {
        crc ^= c;
        for (int i = 0; i < 8; ++i)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
    }
    return ~crc;
}
static string zip(const fs::path &image, V files, V empty) {
    string archive, central;
    V entries = arr();
    for (auto name : empty.items())
        entries.add(name.str() + "/");
    entries.extend(builtin("sorted", {files}));
    check(entries.size() < 65535, "too many release files");
    for (auto item : entries.items()) {
        auto name = item.text;
        bool directory = name.back() == '/';
        string data = directory ? string() : read(image / path(item));
        check(directory || hash(data) == files.at(item).str(), name + ": archive copy changed");
        check(name.size() < 65535 &&
                  archive.size() + central.size() + data.size() + 2 * name.size() + 128 <
                      256 * 1024 * 1024,
              "release ZIP exceeds size limit");
        string body;
        le(body, 20, 2);
        le(body, 0x800);
        le(body, 0x00210000);
        le(body, checksum(data));
        le(body, data.size());
        le(body, data.size());
        le(body, name.size(), 2);
        le(body, 0, 2);
        le(central, 0x02014b50);
        le(central, 0x0314, 2);
        central += body;
        le(central, 0);
        le(central, 0, 2);
        le(central, directory ? 0x41ed0010u : 0x81a40000u);
        le(central, archive.size());
        central += name;
        le(archive, 0x04034b50);
        archive += body;
        archive += name;
        archive += data;
    }
    auto offset = archive.size();
    archive += central;
    le(archive, 0x06054b50);
    le(archive, 0);
    le(archive, entries.size(), 2);
    le(archive, entries.size(), 2);
    le(archive, central.size());
    le(archive, offset);
    le(archive, 0, 2);
    return archive;
}
V Review::seal(const fs::path &image, V approved) {
    List forbidden;
    for (auto &dir : {root, home, image.parent_path()}) {
        for (auto &name : {dir.u8string(), dir.generic_u8string()}) {
            forbidden.emplace_back(name);
            string wide;
            for (auto c : fs::u8path(name).u16string())
                le(wide, c, 2);
            forbidden.emplace_back(wide);
        }
    }
    auto report = approved.at("report"), receipt = contents(image, forbidden);
    receipt.update(obj({{"format", format},
                        {"target", report.at("target")},
                        {"configuration", report.at("delivery")},
                        {"tools", report.at("tools")},
                        {"clang", report.at("clang")},
                        {"provider", report.at("provider")},
                        {"review", approved.at("review_id")}}));
    auto data = json(receipt);
    reject_paths(data, forbidden, "receipt");
    if (std::getenv("MEO_BIND_FAIL_RECEIPT"))
        fail("controlled receipt failure");
    write(image / "receipt.json", data);
    auto expected = hash(data);
    verify_release(image, expected);
    auto files = receipt.at("files");
    files.put("receipt.json", expected);
    auto archive = image.parent_path() / "bundle.zip";
    auto bytes = zip(image, files, receipt.at("empty"));
    write(archive, bytes);
    auto sum = hash(bytes);
    bytes.clear();
    check(hash(read(archive, 256 * 1024 * 1024)) == sum, "archive changed during publication");
    return obj({{"receipt_sha256", expected}, {"archive_sha256", sum}});
}
} // namespace bindgen
