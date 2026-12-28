#include "project.hpp"
#include <iostream>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace bindgen {
void sample(V options);
void Review::execute() {
    auto action = options.at("action"), args = options.at("args"), first = args.at(0);
    auto dest = fs::absolute(path(args.at(-1)));
    if (action == "inspect") {
        publish(dest, json(inspect(first, options.at("constants"), options.at("public-root"),
                                   options.at("symbols"), options.get("provider-version-file"),
                                   options.get("delivery"))));
    } else if (action == "draft") {
        auto data = json(r_draft_decisions(replay(document(path(first)), V())));
        Temporary stage(dest.parent_path());
        auto next = stage.path / "draft.json";
        if (std::getenv("MEO_BIND_FAIL_ALLOCATION"))
            throw std::bad_alloc();
        write(next, data);
        if (std::getenv("MEO_BIND_INTERRUPT_PUBLICATION"))
            fail("interrupted before draft publication");
        std::error_code error;
        fs::create_hard_link(next, dest, error);
        check(!error, "cannot create draft, choose a new output path");
    } else if (action == "review") {
        auto result =
            decisions(replay(document(path(first)), V()), document(path(options.at("decisions"))));
        publish(dest, json(result));
        std::cout << json(result.at("contracts"));
    } else if (action == "verify-constants") {
        auto report = document(dest);
        auto checks = verify_constants(first, report);
        if (options.contains("finals")) {
            check(!options.contains("assertions"), "choose assertions or finals");
            auto target = fs::absolute(path(options.at("finals")));
            Temporary stage(target.parent_path());
            auto fragment = stage.path / "finals.meo";
            write(fragment, r_final_declarations(report.at("constants")).text);
            std::error_code error;
            fs::create_hard_link(fragment, target, error);
            check(!error, "choose a new finals output path");
        }
        if (options.contains("assertions"))
            publish(path(options.at("assertions")), checks.text);
    } else if (action == "generate-package" || action == "generate") {
        auto approved = validate(first, document(path(options.at("review"))));
        if (action == "generate-package")
            return commit(first, approved, dest);
        string result;
        auto contracts = approved.at("contracts");
        for (auto symbol : contracts.items()) {
            auto entry = contracts.at(symbol);
            if (entry.contains("exclude") || entry.contains("manual"))
                continue;
            check(entry.get("scalar_candidate") && !entry.contains("name") &&
                      entry.at("binding").at("outcome") == "direct binding",
                  entry.at("source").str() + ": " + symbol.text +
                      ": reviewed contract requires an adapter, cannot emit scalar binding");
            result += approved.at("report").at("declarations").at(symbol).str() + "\n";
        }
        check(!result.empty(), "no reviewed scalar declarations");
        publish(dest, result);
    } else if (action == "verify-release")
        verify_release(dest, options.at("digest"));
    else if (action == "pin")
        publish(dest, json(inventory(first)));
    else {
        auto pin = document(path(args.at(1)));
        verify(first, pin);
        if (action == "verify")
            return;
        run(V::path(inside(root, path(first))), arr({V::path(compiler), "build", "--locked"}));
        if (action == "stage")
            Review(options).stage(first, dest, pin);
    }
}
static void invoke(const List &argv) {
    auto self = executable(path(argv.front()));
    V args = arr(),
      opts = obj({{"self", V::path(self)},
                  {"root", V::path(fs::current_path())},
                  {"compiler", V::path(self.parent_path() / ("meo" + self.extension().string()))},
                  {"args", args},
                  {"symbols", arr()},
                  {"constants", arr()},
                  {"public-root", arr()},
                  {"ship", arr()}});
    std::map<string, std::set<string>> commands = {
        {"draft", {}},
        {"sample", {}},
        {"inspect", {"constants", "symbols", "public-root", "provider-version-file", "delivery"}},
        {"verify-constants", {"assertions", "finals"}},
        {"review", {"decisions"}},
        {"review-diff", {}},
        {"generate", {"review"}},
        {"generate-package", {"review"}},
        {"generate-support", {"prefix", "slots"}},
        {"pin", {}},
        {"build", {}},
        {"verify", {}},
        {"stage", {"ship"}},
        {"verify-release", {"digest"}}};
    std::set<string> given;
    for (size_t i = 1; i < argv.size(); ++i) {
        auto key = argv[i].text;
        if (key == "--help" || key == "-h") {
            std::cout
                << "meo-bind [--compiler FILE] [--root DIR] COMMAND arguments\n"
                   "draft REPORT NEW_DECISIONS\n"
                   "sample database|canvas|widgets INPUT NEW_WORKSPACE\n"
                   "inspect HEADER OUT [--symbols NAME ...] [--constants NAME ...] [--public-root DIR]\n"
                   "                   [--provider-version-file FILE] [--delivery FILE]\n"
                   "verify-constants HEADER REPORT [--assertions FILE | --finals FILE]\nreview REPORT OUT --decisions "
                   "FILE\n"
                   "review-diff BEFORE AFTER\ngenerate|generate-package HEADER OUT --review FILE\n"
                   "generate-support OUT --prefix NAME --slots N\npin|verify|build PROJECT PIN\n"
                   "stage PROJECT PIN DIR [--ship FILE]\nverify-release DIR --digest SHA256\n";
            return;
        }
        if (key.find("--") != 0) {
            if (!opts.contains("action"))
                opts.put("action", key);
            else
                args.add(key);
            continue;
        }
        key.erase(0, 2);
        check(i + 1 < argv.size() && argv[i + 1].text.find("--") != 0, "missing argument for --" + key);
        given.insert(key);
        if (key == "symbols" || key == "constants") {
            do
                opts.at(key).add(argv[++i]);
            while (i + 1 < argv.size() && argv[i + 1].text.find("--") != 0);
        } else if (key == "public-root" || key == "ship")
            opts.at(key).add(argv[++i]);
        else
            opts.put(key, argv[++i]);
    }
    auto cmd = opts.get("action").text;
    check(commands.count(cmd), "expected an author command, see meo-bind --help");
    for (auto &key : given)
        check(key == "compiler" || key == "root" || commands.at(cmd).count(key),
              "unexpected option --" + key);
    check(args.size() == (cmd == "stage" || cmd == "sample"                      ? 3
                          : cmd == "verify-release" || cmd == "generate-support" ? 1
                                                                                 : 2),
          "wrong argument count for " + cmd);
    if (cmd == "sample")
        return sample(opts);
    if (cmd == "review-diff") {
        std::cout << json(r_changes(document(path(args.at(0))), document(path(args.at(1)))));
    } else if (cmd == "generate-support") {
        auto file = path(args.at(0)), root = fs::canonical(path(opts.at("root")));
        auto data = r_support_header(opts.at("prefix"), builtin("int", {opts.at("slots")}));
        check(below(fs::weakly_canonical(fs::absolute(file)), root) && file.extension() == ".h" &&
                  !fs::is_symlink(file) &&
                  (!fs::exists(file) || read(file).find("/* Generated Meo resource support. */\n") == 0),
              "expected a new or generated package-local support header");
        publish(file, data.text);
    } else
        Review(opts).execute();
}
} // namespace bindgen
#ifdef _WIN32
int wmain(int argc, wchar_t **argv) {
    _setmode(_fileno(stdout), _O_BINARY);
#else
int main(int argc, char **argv) {
    setenv("LC_ALL", "C", 1);
#endif
    using namespace bindgen;
    watch_signals();
    int status = 0;
    try {
        Rules rules;
        List args;
        for (int i = 0; i < argc; ++i)
            args.emplace_back(fs::path(argv[i]).u8string());
        invoke(args);
    } catch (const std::bad_alloc &) {
        std::fputs("native review: allocation failed\n", stderr);
        status = 1;
    } catch (const std::exception &error) {
        std::cerr << "native review: " << error.what() << '\n';
        status = 1;
    }
    if (cleanup_failed() || Table::live) {
        std::cerr << "meo-bind: incomplete resource cleanup\n";
        return 1;
    }
    if (std::getenv("MEO_BIND_REPORT"))
        std::cerr << "meo-bind: live tables=0 children=0 directories=0\n";
    return status;
}
