// sabyOS app debug helper (Hotfix 47) - C++ version, no Python.
//
//   sabyos-app-debug list           JSON list of apps that can be started with
//                                   debug output on (from .desktop files)
//   sabyos-app-debug env            JSON extra environment variables for a
//                                   debug run
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static std::string prefix() {
    const char *v = std::getenv("SABYOS_ROOT");
    std::string p = v ? v : "";
    while (!p.empty() && p.back() == '/') p.pop_back();
    return p;
}

static std::string homeDir() {
    const char *h = std::getenv("HOME");
    if (h && *h) return h;
    const char *pw = std::getenv("USER");
    (void)pw;
    return "~";
}

static std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

static std::string lower(std::string s) {
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

static std::string casefold(const std::string &s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) out.push_back((char)std::tolower(c));
    return out;
}

static std::string baseName(const std::string &p) {
    size_t pos = p.find_last_of('/');
    return pos == std::string::npos ? p : p.substr(pos + 1);
}

static std::string jsonEscape(const std::string &s) {
    std::string out;
    out.reserve(s.size() + 8);
    static const char hex[] = "0123456789abcdef";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    out += "\\u00";
                    out += hex[(c >> 4) & 0xf];
                    out += hex[c & 0xf];
                } else {
                    out.push_back((char)c);
                }
        }
    }
    return out;
}

static std::vector<std::string> applicationDirs() {
    std::vector<std::string> dirs;
    dirs.push_back(prefix() + "/usr/share/applications");
    const char *xdg = std::getenv("XDG_DATA_HOME");
    std::string dataHome = (xdg && *xdg) ? xdg : homeDir() + "/.local/share";
    std::string user = dataHome + "/applications";
    if (std::find(dirs.begin(), dirs.end(), user) == dirs.end()) dirs.push_back(user);
    return dirs;
}

static void collectDesktopFiles(const fs::path &folder, const fs::path &base,
                                std::map<std::string, std::string> &found) {
    std::error_code ec;
    std::vector<fs::directory_entry> entries;
    for (auto it = fs::directory_iterator(folder, ec);
         !ec && it != fs::directory_iterator(); it.increment(ec)) {
        entries.push_back(*it);
    }
    std::sort(entries.begin(), entries.end(), [](const fs::directory_entry &a,
                                                 const fs::directory_entry &b) {
        return a.path().filename().string() < b.path().filename().string();
    });
    for (const auto &entry : entries) {
        std::error_code ec2;
        if (entry.is_directory(ec2)) {
            collectDesktopFiles(entry.path(), base, found);
        } else if (entry.is_regular_file(ec2)) {
            const std::string name = entry.path().filename().string();
            if (name.size() < 8 || name.compare(name.size() - 8, 8, ".desktop") != 0)
                continue;
            std::string rel = fs::relative(entry.path(), base, ec2).generic_string();
            if (ec2) rel = entry.path().filename().string();
            std::string id = rel;
            for (char &c : id)
                if (c == '/') c = '-';
            found[id] = entry.path().string();
        }
    }
}

static std::vector<std::pair<std::string, std::string>> desktopFiles() {
    std::map<std::string, std::string> found;
    for (const std::string &folder : applicationDirs()) {
        std::error_code ec;
        if (!fs::is_directory(folder, ec)) continue;
        collectDesktopFiles(fs::path(folder), fs::path(folder), found);
    }
    return std::vector<std::pair<std::string, std::string>>(found.begin(), found.end());
}

static std::map<std::string, std::string> parseDesktop(const std::string &path) {
    std::map<std::string, std::string> values;
    std::ifstream in(path);
    if (!in) return values;
    std::string line;
    bool inEntry = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line[0] == '[') {
            inEntry = trim(line) == "[Desktop Entry]";
            continue;
        }
        size_t l = 0;
        while (l < line.size() && std::isspace((unsigned char)line[l])) ++l;
        if (!inEntry || line.find('=') == std::string::npos ||
            (l < line.size() && line[l] == '#'))
            continue;
        size_t eq = line.find('=');
        std::string key = trim(line.substr(0, eq));
        if (key.find('[') != std::string::npos) continue;
        std::string val = trim(line.substr(eq + 1));
        if (!values.count(key)) values[key] = val;
    }
    return values;
}

static std::vector<std::string> parseExec(const std::string &raw) {
    std::vector<std::string> args;
    std::string cur;
    bool inArg = false;
    char quote = 0;
    size_t i = 0, n = raw.size();
    auto isEscapable = [](char c) {
        return c == '"' || c == '`' || c == '$' || c == '\\';
    };
    while (i < n) {
        char c = raw[i];
        if (quote) {
            if (c == quote) {
                quote = 0;
            } else if (c == '\\' && i + 1 < n && isEscapable(raw[i + 1])) {
                ++i;
                cur.push_back(raw[i]);
            } else {
                cur.push_back(c);
            }
            ++i;
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
            inArg = true;
            ++i;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\n') {
            if (inArg || !cur.empty()) {
                args.push_back(cur);
                cur.clear();
                inArg = false;
            }
            ++i;
            continue;
        }
        if (c == '\\' && i + 1 < n) {
            ++i;
            cur.push_back(raw[i]);
            inArg = true;
            ++i;
            continue;
        }
        cur.push_back(c);
        inArg = true;
        ++i;
    }
    if (inArg || !cur.empty()) args.push_back(cur);

    const std::string fieldCodes = "fFuUdDnNickvm";
    std::vector<std::string> cleaned;
    for (const std::string &arg : args) {
        std::string out;
        size_t j = 0;
        while (j < arg.size()) {
            char ch = arg[j];
            if (ch == '%' && j + 1 < arg.size()) {
                char nxt = arg[j + 1];
                if (nxt == '%') {
                    out.push_back('%');
                    j += 2;
                    continue;
                }
                if (fieldCodes.find(nxt) != std::string::npos) {
                    j += 2;
                    continue;
                }
            }
            out.push_back(ch);
            ++j;
        }
        if (!out.empty()) cleaned.push_back(out);
    }
    return cleaned;
}

static bool isRegularFile(const std::string &path) {
    std::error_code ec;
    return fs::is_regular_file(path, ec);
}

static bool commandExists(const std::vector<std::string> &argv) {
    if (argv.empty()) return false;
    const std::string &first = argv[0];
    if (!first.empty() && first[0] == '/') {
        return isRegularFile(prefix() + first) || isRegularFile(first);
    }
    const char *penv = std::getenv("PATH");
    std::string path = penv ? penv : "/usr/local/bin:/usr/bin:/bin";
    size_t start = 0;
    while (start <= path.size()) {
        size_t end = path.find(':', start);
        if (end == std::string::npos) end = path.size();
        std::string folder = path.substr(start, end - start);
        if (!folder.empty() && isRegularFile(folder + "/" + first)) return true;
        if (end == path.size()) break;
        start = end + 1;
    }
    return false;
}

static bool isWine(const std::vector<std::string> &argv) {
    static const std::set<std::string> commands = {
        "sabyos-win-runner", "sabyos-windows-app", "sabyos-wine-exec",
        "wine", "wine64", "wine32", "umu-run", "winetricks"};
    size_t limit = std::min<size_t>(3, argv.size());
    for (size_t i = 0; i < limit; ++i) {
        if (commands.count(baseName(argv[i]))) return true;
    }
    for (size_t i = 0; i < limit; ++i) {
        if (argv[i].find("sabyos-win-runner") != std::string::npos ||
            argv[i].find("sabyos-windows-app") != std::string::npos)
            return true;
    }
    return false;
}

struct App {
    std::string id, name, comment, icon;
    std::vector<std::string> command;
    bool wine = false;
    bool terminal = false;
};

static std::vector<App> listApps() {
    std::vector<App> apps;
    for (const auto &item : desktopFiles()) {
        const std::string &desktopId = item.first;
        const auto values = parseDesktop(item.second);
        auto get = [&](const std::string &key, const std::string &def = "") {
            auto it = values.find(key);
            return it == values.end() ? def : it->second;
        };
        if (get("Type", "Application") != "Application") continue;
        if (lower(get("Hidden")) == "true") continue;
        if (lower(get("NoDisplay")) == "true") continue;
        std::string name = trim(get("Name"));
        std::vector<std::string> argv = parseExec(get("Exec"));
        if (name.empty() || argv.empty()) continue;
        if (!commandExists(argv)) continue;
        App a;
        a.id = desktopId;
        a.name = name;
        a.comment = get("Comment");
        a.icon = get("Icon");
        a.command = argv;
        a.wine = isWine(argv);
        a.terminal = lower(get("Terminal")) == "true";
        apps.push_back(a);
    }
    std::sort(apps.begin(), apps.end(), [](const App &a, const App &b) {
        const std::string an = casefold(a.name), bn = casefold(b.name);
        if (an != bn) return an < bn;
        return a.id < b.id;
    });
    return apps;
}

static void printApps(const std::vector<App> &apps) {
    if (apps.empty()) {
        std::cout << "[]\n";
        return;
    }
    std::cout << "[\n";
    for (size_t i = 0; i < apps.size(); ++i) {
        const App &a = apps[i];
        std::cout << " {\n";
        std::cout << "  \"id\": \"" << jsonEscape(a.id) << "\",\n";
        std::cout << "  \"name\": \"" << jsonEscape(a.name) << "\",\n";
        std::cout << "  \"comment\": \"" << jsonEscape(a.comment) << "\",\n";
        std::cout << "  \"icon\": \"" << jsonEscape(a.icon) << "\",\n";
        if (a.command.empty()) {
            std::cout << "  \"command\": [],\n";
        } else {
            std::cout << "  \"command\": [\n";
            for (size_t j = 0; j < a.command.size(); ++j) {
                std::cout << "   \"" << jsonEscape(a.command[j]) << "\"";
                if (j + 1 < a.command.size()) std::cout << ",";
                std::cout << "\n";
            }
            std::cout << "  ],\n";
        }
        std::cout << "  \"wine\": " << (a.wine ? "true" : "false") << ",\n";
        std::cout << "  \"terminal\": " << (a.terminal ? "true" : "false") << "\n";
        std::cout << " }";
        if (i + 1 < apps.size()) std::cout << ",";
        std::cout << "\n";
    }
    std::cout << "]\n";
}

static int printEnv() {
    std::cout << "{"
              << "\"QT_LOGGING_RULES\": \"*=true\", "
              << "\"G_MESSAGES_DEBUG\": \"all\", "
              << "\"GST_DEBUG\": \"2\", "
              << "\"ELECTRON_ENABLE_LOGGING\": \"1\", "
              << "\"MESA_DEBUG\": \"1\", "
              << "\"LIBGL_DEBUG\": \"verbose\", "
              << "\"WINEDEBUG\": \"fixme-all,err+all,warn+all\""
              << "}\n";
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        std::cout << "Usage: sabyos-app-debug list|env\n";
        return 0;
    }
    const std::string cmd = argv[1];
    if (cmd == "-h" || cmd == "--help" || cmd == "help") {
        std::cout << "Usage: sabyos-app-debug list|env\n";
        return 0;
    }
    if (cmd == "list") {
        printApps(listApps());
        return 0;
    }
    if (cmd == "env") return printEnv();
    std::cerr << "Unknown command: " << cmd << "\n";
    return 2;
}
