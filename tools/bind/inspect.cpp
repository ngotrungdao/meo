// Clang is the only C parser. All probes are unevaluated declarations.
#include "value.hpp"
#include <sstream>
#include <regex>
namespace bindgen {
V identify(V sources, const V &path) {
    auto p = fs::u8path(path.text);
    auto root = fs::u8path(sources.at("tool").at("root").text);
    return sources.at("by_path").get(V::path(fs::weakly_canonical(root / p)), "<frontend>");
}
V locations(const V &tool, const V &entry, const V &roots) {
    V files = obj(), lines = obj(), by_path = obj();
    for (auto &filename : tool.at("dependencies").items()) {
        V key = tool.at("dependencies").at(filename);
        auto p = fs::u8path(filename.text);
        bool public_file = entry == filename;
        for (auto &root : roots.items()) {
            auto r = p.lexically_relative(fs::u8path(root.text));
            if (!r.empty() && *r.begin() != "..")
                public_file = true;
        }
        by_path.put(filename, key);
        files.put(key, public_file ? "public"
                       : key.text.find("@install/") == 0 || fs::u8path(key.text).is_absolute()
                           ? "system"
                           : "private");
        if (public_file) {
            V starts = arr({0});
            string text = read(p);
            for (size_t i = 0; i < text.size(); ++i)
                if (text[i] == '\n')
                    starts.add(i + 1);
            lines.put(key, arr({text, starts}));
        }
    }
    return obj(
        {{"by_path", by_path}, {"files", files}, {"lines", lines}, {"tool", tool}, {"current", V()}});
}

V macros(V sources, V flags, V requested) {
    V visible = obj(), hidden = obj(), file;
    auto text = clang(sources.at("tool"), flags + arr({"-E", "-dD", "-"}), "");
    std::istringstream stream(text.text);
    int line = 1;
    for (string row; std::getline(stream, row); ++line) {
        if (row.substr(0, 2) == "# ") {
            auto quote = row.find('"'), end = row.rfind('"');
            if (end > quote) {
                auto path = parse(row.substr(quote, end - quote + 1));
                file = path.text.front() == '<' ? V() : identify(sources, path);
                line = std::stoi(row.substr(2)) - 1;
                continue;
            }
        }
        bool define = row.compare(0, 8, "#define ") == 0;
        if (!define && row.compare(0, 7, "#undef "))
            continue;
        size_t a = define ? 8 : 7, b = a;
        while (b < row.size() && (row[b] == '_' || std::isalnum((unsigned char)row[b])))
            ++b;
        string name = row.substr(a, b - a), body = row.substr(b);
        if (visible.contains(name))
            visible.method("pop", {name});
        if (hidden.contains(name))
            hidden.method("pop", {name});
        if (!define)
            continue;
        V lines = sources.at("lines").get(file);
        if (!lines) {
            if (requested.contains(name))
                hidden.put(name, sources.at("files").contains(file)
                                     ? sources.at("files").at(file).text + " macro in " + file.str() +
                                           ":" + std::to_string(line)
                                     : "predefined or command-line macro");
            continue;
        }
        if (line <= 0 || size_t(line) > lines.at(1).size())
            continue;
        size_t start = lines.at(1).at(line - 1).index(),
               offset = lines.data->values[0].text.find(name, start);
        if (offset > start + row.size() + 64)
            offset = start;
        V place = r_point(sources, obj({{"source", file}, {"offset", offset}}), false);
        bool function = !body.empty() && body[0] == '(';
        visible.put(name, obj({{"location", place},
                               {"definition", V(body).method("strip")},
                               {"classification", function ? "adapter" : "macro"},
                               {"reason", function ? "function-like macro requires an adapter"
                                                   : "request --constants for an integer measurement"}}));
    }
    return arr({visible, hidden});
}

V missing(V sources, V names, V macros) {
    V out = obj();
    if (!names)
        return out;
    std::regex directive(R"(\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b(.*))");
    for (V file : sources.at("lines").items()) {
        std::istringstream lines(sources.at("lines").at(file).at(0).text);
        List stack;
        int n = 0;
        for (string row; std::getline(lines, row);) {
            ++n;
            std::smatch match;
            if (row.size() < 2048 && std::regex_match(row, match, directive)) {
                if (!stack.empty() && match[1] == "endif")
                    stack.pop_back();
                else if (!stack.empty() && (match[1] == "elif" || match[1] == "else"))
                    stack.back().text += " / " + V(row).method("strip").text;
                else
                    stack.emplace_back("#" + match[1].str() + match[2].str());
                continue;
            }
            for (V name : names.items()) {
                auto pos = row.find(name.text);
                if (pos == string::npos)
                    continue;
                auto part = [](char c) { return c == '_' || std::isalnum((unsigned char)c); };
                if ((pos && part(row[pos - 1])) ||
                    (pos + name.size() < row.size() && part(row[pos + name.size()])))
                    continue;
                string why = "no active top-level declaration";
                if (!stack.empty()) {
                    why += " under " + V(" / ").method("join", {arr(stack)}).text;
                    if (stack[0].text.find("#ifndef ") == 0) {
                        auto key = V(stack[0].text.substr(8)).method("strip");
                        auto loc = macros.get(key, obj()).get("location");
                        if (loc && loc.at("file") != file)
                            why += ", guard " + key.str() + " defined at " + r_where(loc).str();
                    }
                }
                out.method("setdefault", {name, arr()})
                    .add(file.text + ":" + std::to_string(n) + ": " + why);
            }
        }
    }
    return out;
}

V layouts(const V &tool, const V &flags, const V &sources) {
    auto data = clang(tool,
                      flags + arr({"-fsyntax-only", "-Xclang", "-fdump-record-layouts-complete",
                                   "-Xclang", "-fdump-record-layouts-simple", "-"}),
                      "");
    V result = obj();
    std::istringstream in(data.text);
    string name;
    V record;
    for (string line; std::getline(in, line);) {
        string s = V(line).method("strip").text;
        if (!s.compare(0, 6, "Type: ")) {
            name = s.substr(6);
            std::smatch m;
            if (name.size() < 2048 &&
                std::regex_search(name, m,
                                  std::regex(R"(\((?:unnamed|anonymous) at (.+):(\d+):(\d+)\)$)")))
                name = identify(sources, m[1].str()).text + ":" + m[2].str() + ":" + m[3].str();
            record = obj();
        } else if (!s.compare(0, 5, "Size:"))
            record.put("size_bits", std::stoi(s.substr(5)));
        else if (!s.compare(0, 10, "Alignment:"))
            record.put("alignment_bits", std::stoi(s.substr(10)));
        else if (!s.compare(0, 13, "FieldOffsets:")) {
            auto open = s.find('['), close = s.find(']');
            if (open >= close || close == string::npos)
                continue;
            V offsets = arr();
            std::istringstream fields(s.substr(open + 1, close - open - 1));
            for (string field; std::getline(fields, field, ',');)
                offsets.add(std::stoi(field));
            record.put("offsets_bits", offsets);
            result.put(name, result.contains(name) ? V() : record);
        }
    }
    return result;
}

// Filtered Clang ASTs comprise a stream of top-level objects.
static V next_node(const string &text, size_t &pos) {
    size_t begin = text.find_first_not_of(" \r\n\t", pos);
    check(begin != string::npos && text[begin] == '{', "missing Clang type probe");
    int depth = 0;
    bool quoted = false;
    for (pos = begin; pos < text.size(); ++pos) {
        char c = text[pos];
        if (quoted && c == '\\') {
            ++pos;
            continue;
        }
        if (c == '"')
            quoted = !quoted;
        if (quoted)
            continue;
        if (c == '{')
            ++depth;
        if (c == '}' && !--depth) {
            ++pos;
            return parse(text.substr(begin, pos - begin));
        }
    }
    fail("incomplete Clang type probe");
}
V types(const V &tool, const V &flags, const V &functions, const V &records, const V &enums) {
    std::set<string> undef;
    List keys;
    string code;
    auto add = [&](List key, string expression) {
        string id = "__meo_discover_" + std::to_string(keys.size());
        keys.push_back(V::list(key, V::Tuple));
        code += "typedef " + (expression[0] == '[' ? "int " + id + expression : expression + " " + id) +
                ";\n";
    };
    auto valid = [](const string &s) { return pattern("fullmatch", {"[a-zA-Z_]\\w*", s}); };
    for (V name : functions.items())
        if (valid(name.text)) {
            undef.insert(name.text);
            add({"function", name}, "__typeof__(" + name.text + ")");
        }
    for (V tag : records.items()) {
        V record = records.at(tag), spelling = record.at(0);
        if (!spelling)
            continue;
        undef.insert(spelling.method("split").at(-1).text);
        for (V field : record.at(1).items()) {
            V name = field.get("name", "");
            if (!valid(name.text))
                continue;
            if (field.get("isBitfield")) {
                auto t = field.at("type");
                string base = t.get("desugaredQualType", t.at("qualType")).text;
                if (pattern("fullmatch",
                            {"(_Bool|((unsigned |signed )?(char|int|short|long|long long)))", base}))
                    add({"storage", tag, name}, "[1 + sizeof(" + base + ") * __CHAR_BIT__]");
            } else {
                undef.insert(name.text);
                add({"field", tag, name}, "__typeof__(((" + spelling.text + " *)0)->" + name.text + ")");
            }
        }
    }
    List integers = {"_Bool", "char",           "signed char", "unsigned char",
                     "short", "unsigned short", "int",         "unsigned int",
                     "long",  "unsigned long",  "long long",   "unsigned long long"};
    for (V tag : enums.items()) {
        V spelling = enums.at(tag);
        if (!spelling)
            continue;
        undef.insert(spelling.method("split").at(-1).text);
        string expr = "0";
        for (size_t i = 0; i < integers.size(); ++i)
            expr += "+" + std::to_string(i + 1) + "*__builtin_types_compatible_p(" + spelling.text + "," +
                    integers[i].text + ")";
        add({"representation", tag}, "[1+(" + expr + ")]");
        add({"bytes", tag}, "[1+sizeof(" + spelling.text + ")]");
        add({"alignment", tag}, "[1+__alignof__(" + spelling.text + ")]");
    }
    V out = obj();
    if (!keys.size())
        return out;
    string header;
    for (auto &name : undef)
        header += "#undef " + name + "\n";
    auto dump =
        clang(tool,
              flags + arr({"-Wno-deprecated-declarations", "-fsyntax-only", "-Xclang", "-ast-dump=json",
                           "-Xclang", "-ast-dump-filter", "-Xclang", "__meo_discover_", "-"}),
              header + code);
    size_t pos = 0, i = 0;
    for (auto &key : keys) {
        V node = next_node(dump.text, pos);
        check(node.at("name").text == "__meo_discover_" + std::to_string(i++) &&
                  node.at("kind") == "TypedefDecl",
              "unexpected Clang type probe");
        V tree = r_type_nodes(node).at(0);
        if (tree.at("kind") == "ConstantArrayType") {
            V value = tree.at("size") - 1;
            if (key.at(0) == "representation")
                value = value.index() <= 0 || size_t(value.index()) > integers.size()
                            ? V("unknown")
                            : integers[value.index() - 1];
            out.put(key, value);
        } else
            out.put(key, r_describe(r_type_nodes(tree).at(-1)));
    }
    check(dump.text.find_first_not_of(" \t\r\n", pos) == string::npos, "unexpected extra type probes");
    return out;
}
} // namespace bindgen
