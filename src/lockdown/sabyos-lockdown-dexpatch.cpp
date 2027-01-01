// sabyOS LOCKDOWN Protocol DexPatch injection - C++17, no Python.
// Starts DexHelper.exe inject in the running game's Proton wine64 without
// LD_PRELOAD/LD_AUDIT (Hotfix 36).
#include "common.h"
#include <csignal>

using namespace saby;

static std::string PREFIX;
static std::string PROC;
static const char *APPID = "2780980";
static const char *GAME_PROC = "LockdownProtocol-Win64-Shipping.exe";
static const char *HELPER_EXE = "DexHelper.exe";
static const char *PATCH_DLL = "DexPatch.dll";
static const char *HELPER_DIR = "DexLauncher";
static const char *PATCH_DIR1 = "DexPatch";
static const char *PATCH_DIR2 = "dexpatch";
static const std::vector<std::string> WINE_PRELOADERS = {"wine64-preloader", "wine-preloader"};
static const std::vector<std::string> CLEAR_ENV = {
    "WINESERVERSOCKET", "TEMP", "TMP", "TMPDIR", "LD_PRELOAD", "LD_AUDIT"};
static const int TIMEOUT = 120;

struct ProcInfo {
    int pid = 0;
    std::string exe, cmdline, prefix, wine;
    std::map<std::string, std::string> env;
};

static bool isPe(const std::string &path) {
    std::string data;
    if (!readFile(path, data)) return false;
    return data.size() >= 2 && data[0] == 'M' && data[1] == 'Z';
}

static std::string readLinkTarget(const std::string &path) {
    char buf[4096];
    ssize_t n = ::readlink(path.c_str(), buf, sizeof(buf) - 1);
    if (n < 0) return "";
    buf[n] = 0;
    return std::string(buf);
}

static std::map<std::string, std::string> parseEnviron(const std::string &raw) {
    std::map<std::string, std::string> env;
    size_t start = 0;
    while (start < raw.size()) {
        size_t end = raw.find('\0', start);
        if (end == std::string::npos) end = raw.size();
        std::string item = raw.substr(start, end - start);
        start = end + 1;
        size_t eq = item.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        env[item.substr(0, eq)] = item.substr(eq + 1);
    }
    return env;
}

static std::string winePrefixFromEnv(const std::map<std::string, std::string> &env) {
    auto it = env.find("WINEPREFIX");
    std::string prefix = it != env.end() ? it->second : "";
    if (prefix.empty()) {
        it = env.find("STEAM_COMPAT_DATA_PATH");
        if (it != env.end() && !it->second.empty()) prefix = joinPath(it->second, "pfx");
    }
    return prefix;
}

static std::string wineExecutable(const std::string &exe, const std::string &mapsText) {
    std::vector<std::string> candidates;
    if (!exe.empty()) candidates.push_back(exe);
    for (const auto &line : splitLines(mapsText)) {
        size_t idx = line.find(" /");
        if (idx == std::string::npos) continue;
        std::string path = trim(line.substr(idx + 1));
        if (endsWith(path, " (deleted)")) path = path.substr(0, path.size() - 10);
        if (!path.empty()) candidates.push_back(path);
    }
    std::string wine64, wine;
    for (const auto &path : candidates) {
        std::string name = baseName(path);
        std::string folder = dirName(path);
        if (folder.empty()) continue;
        if (name == "wine64" ||
            std::find(WINE_PRELOADERS.begin(), WINE_PRELOADERS.end(), name) != WINE_PRELOADERS.end()) {
            if (wine64.empty()) wine64 = joinPath(folder, "wine64");
        } else if (name == "wine") {
            if (wine.empty()) wine = joinPath(folder, "wine");
        }
    }
    for (const std::string &path : {wine64, wine}) {
        if (!path.empty() && isFile(path) && ::access(path.c_str(), X_OK) == 0) return path;
    }
    return "";
}

static std::vector<ProcInfo> gameProcesses() {
    std::vector<ProcInfo> found;
    std::vector<int> pids;
    for (const auto &name : listDir(PROC)) {
        bool digits = !name.empty();
        for (char c : name) if (!std::isdigit((unsigned char)c)) { digits = false; break; }
        if (digits) pids.push_back(std::atoi(name.c_str()));
    }
    std::sort(pids.begin(), pids.end());
    for (int pid : pids) {
        std::string base = joinPath(PROC, std::to_string(pid));
        if (!isDir(base)) continue;
        std::string cmdRaw;
        if (!readFile(joinPath(base, "cmdline"), cmdRaw)) continue;
        for (char &c : cmdRaw) if (c == '\0') c = ' ';
        std::string cmd = trim(cmdRaw);
        std::string maps;
        if (cmd.find(GAME_PROC) == std::string::npos) {
            if (cmd.find("wine") == std::string::npos) continue;
            readFile(joinPath(base, "maps"), maps);
            if (maps.find(GAME_PROC) == std::string::npos) continue;
        } else {
            readFile(joinPath(base, "maps"), maps);
        }
        std::string exe = readLinkTarget(joinPath(base, "exe"));
        std::string envRaw;
        readFile(joinPath(base, "environ"), envRaw);
        auto env = parseEnviron(envRaw);
        std::string prefix = winePrefixFromEnv(env);
        std::string wine = wineExecutable(exe, maps);
        ProcInfo p;
        p.pid = pid;
        p.exe = exe;
        p.cmdline = cmd;
        p.prefix = prefix;
        p.wine = wine;
        p.env = env;
        found.push_back(p);
    }
    return found;
}

static const ProcInfo *pickGame(const std::vector<ProcInfo> &found) {
    for (const auto &p : found) {
        if (p.prefix.empty() || p.wine.empty()) continue;
        if (!isDir(joinPath(p.prefix, "drive_c"))) continue;
        return &p;
    }
    return nullptr;
}

static std::pair<std::string, std::string> dexPaths() {
    std::string helper = envStr("SABYOS_DEXHELPER_EXE");
    std::string patch = envStr("SABYOS_DEXPATCH_DLL");
    std::vector<std::string> dataRoots;
    std::string xdg = trim(envStr("XDG_DATA_HOME"));
    if (!xdg.empty() && xdg[0] == '/' && PREFIX.empty()) dataRoots.push_back(xdg);
    for (const auto &home : homeDirs(PREFIX))
        dataRoots.push_back(joinPath(joinPath(home, ".local"), "share"));
    if (helper.empty()) {
        for (const auto &data : dataRoots) {
            std::string cand = joinPath(joinPath(data, HELPER_DIR), HELPER_EXE);
            if (isFile(cand)) { helper = cand; break; }
        }
    }
    if (patch.empty()) {
        for (const auto &data : dataRoots) {
            std::string cand = joinPath(joinPath(joinPath(data, PATCH_DIR1), PATCH_DIR2), PATCH_DLL);
            if (isFile(cand)) { patch = cand; break; }
        }
    }
    return {helper, patch};
}

static std::string prefixUser(const std::string &prefix) {
    std::string users = joinPath(joinPath(prefix, "drive_c"), "users");
    if (isDir(joinPath(users, "steamuser"))) return "steamuser";
    for (const auto &n : listDir(users)) {
        if (lower(n) == "public") continue;
        if (isDir(joinPath(users, n))) return n;
    }
    return "";
}

static void wineHostEnv(std::map<std::string, std::string> &env, const std::string &wine) {
    std::string files = dirName(dirName(wine));
    std::vector<std::string> dllPaths;
    for (const auto &rel : {std::string("lib64/wine"), std::string("lib/wine")}) {
        std::string p = joinPath(files, rel);
        if (isDir(p)) dllPaths.push_back(p);
    }
    if (!dllPaths.empty()) {
        std::string joined;
        for (size_t i = 0; i < dllPaths.size(); ++i) {
            if (i) joined += ":";
            joined += dllPaths[i];
        }
        env["WINEDLLPATH"] = joined;
    }
    std::vector<std::string> libPaths;
    for (const auto &rel : {std::string("lib64"), std::string("lib")}) {
        std::string p = joinPath(files, rel);
        if (isDir(p)) libPaths.push_back(p);
    }
    if (!libPaths.empty()) {
        std::string joined;
        for (size_t i = 0; i < libPaths.size(); ++i) {
            if (i) joined += ":";
            joined += libPaths[i];
        }
        auto it = env.find("LD_LIBRARY_PATH");
        std::string old = it != env.end() ? it->second : "";
        if (!old.empty()) joined += ":" + old;
        env["LD_LIBRARY_PATH"] = joined;
    }
}

static bool copyFileDex(const std::string &src, const std::string &dest, std::string &err) {
    std::string dir = dirName(dest);
    if (!makeDirs(dir)) { err = std::strerror(errno); return false; }
    std::string tmp = dest + ".sabyos-new-" + std::to_string(::getpid());
    std::string data;
    if (!readFile(src, data)) { err = std::strerror(errno); return false; }
    int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { err = std::strerror(errno); return false; }
    size_t off = 0;
    while (off < data.size()) {
        ssize_t w = ::write(fd, data.data() + off, data.size() - off);
        if (w <= 0) { err = std::strerror(errno); ::close(fd); ::unlink(tmp.c_str()); return false; }
        off += (size_t)w;
    }
    ::close(fd);
    ::chmod(tmp.c_str(), 0644);
    if (::rename(tmp.c_str(), dest.c_str()) != 0) {
        err = std::strerror(errno);
        ::unlink(tmp.c_str());
        return false;
    }
    return true;
}

static Json processJson(const std::vector<ProcInfo> &found) {
    Json arr = Json::array();
    for (const auto &p : found) {
        Json j = Json::object();
        j.set("pid", Json::integer(p.pid));
        j.set("exe", Json::str(p.exe));
        j.set("prefix", Json::str(p.prefix));
        j.set("wine", Json::str(p.wine));
        arr.push(j);
    }
    return arr;
}

static Json statusJson() {
    auto found = gameProcesses();
    const ProcInfo *game = pickGame(found);
    auto paths = dexPaths();
    const std::string &helper = paths.first;
    const std::string &patch = paths.second;
    std::string patchSha;
    bool hasPatchSha = false;
    if (!patch.empty() && isFile(patch)) {
        hasPatchSha = sha256File(patch, patchSha);
    }
    Json root = Json::object();
    root.set("ok", Json::boolean(true));
    root.set("game", Json::str("LOCKDOWN Protocol"));
    root.set("appid", Json::str(APPID));
    root.set("game_running", Json::boolean(!found.empty()));
    root.set("processes", processJson(found));
    root.set("wine", game ? Json::str(game->wine) : Json::null());
    root.set("prefix", game ? Json::str(game->prefix) : Json::null());
    std::string user = game ? prefixUser(game->prefix) : "";
    root.set("prefix_user", game && !user.empty() ? Json::str(user) : Json::null());
    bool ldPreload = false;
    if (game) {
        auto it = game->env.find("LD_PRELOAD");
        ldPreload = it != game->env.end() && !it->second.empty();
    }
    root.set("ld_preload", Json::boolean(ldPreload));
    root.set("helper_exe", helper.empty() ? Json::null() : Json::str(helper));
    root.set("helper_ok", Json::boolean(!helper.empty() && isPe(helper)));
    root.set("patch_dll", patch.empty() ? Json::null() : Json::str(patch));
    root.set("patch_ok", Json::boolean(!patch.empty() && isPe(patch)));
    root.set("patch_sha256", hasPatchSha ? Json::str(patchSha) : Json::null());
    return root;
}

static void parseProtocol(const std::string &text, std::vector<std::string> *messages,
                          bool &sawResult, bool &result) {
    sawResult = false;
    result = false;
    for (const auto &raw : splitLines(text)) {
        std::string line = trim(raw);
        if (line.empty()) continue;
        size_t sp = line.find(' ');
        std::string tag = sp == std::string::npos ? line : line.substr(0, sp);
        std::string rest = sp == std::string::npos ? "" : trim(line.substr(sp + 1));
        if (tag == "result") {
            sawResult = true;
            result = lower(rest) == "yes";
        } else if (messages && !rest.empty()) {
            if (tag == "info") messages->push_back(rest);
            else if (tag == "warn") messages->push_back("Warning: " + rest);
            else if (tag == "good") messages->push_back(rest);
            else if (tag == "error") messages->push_back("Error: " + rest);
        }
    }
}

static int cmdInject() {
    std::cout << "sabyOS LOCKDOWN Protocol DexPatch injection\n";
    std::cout << "--------------------------------------------\n";
    if (!isDir(PROC)) {
        std::cout << "The process list is not readable: " << PROC << "\n";
        return 1;
    }
    auto found = gameProcesses();
    const ProcInfo *game = pickGame(found);
    if (!game) {
        if (!found.empty()) {
            std::cout << "LOCKDOWN Protocol runs, but its Proton wine or prefix was not found.\n";
        } else {
            std::cout << "LOCKDOWN Protocol is not running.\n";
        }
        std::cout << "Start the game from Steam, wait until the lobby shows,\n";
        std::cout << "then run this command again.\n";
        return 1;
    }
    const std::string prefix = game->prefix;
    std::string user = prefixUser(prefix);
    if (user.empty()) {
        std::cout << "Could not find a user folder in the Proton prefix: " << prefix << "\n";
        return 1;
    }
    auto paths = dexPaths();
    const std::string &helper = paths.first;
    const std::string &patch = paths.second;
    if (helper.empty() || !isPe(helper)) {
        std::cout << "DexHelper.exe was not found: "
                  << (helper.empty() ? "~/.local/share/DexLauncher/DexHelper.exe" : helper) << "\n";
        std::cout << "Start DexLauncher once and press Load. It downloads DexPatch\n";
        std::cout << "and unpacks DexHelper.exe. Then run this command again.\n";
        return 1;
    }
    if (patch.empty() || !isPe(patch)) {
        std::cout << "DexPatch.dll was not downloaded yet: "
                  << (patch.empty() ? "~/.local/share/DexPatch/dexpatch/DexPatch.dll" : patch) << "\n";
        std::cout << "Start DexLauncher, press Load once (it downloads DexPatch),\n";
        std::cout << "then run this command again.\n";
        return 1;
    }
    std::string winDll = "C:\\users\\" + user + "\\AppData\\Local\\DexPatch\\dexpatch\\" + PATCH_DLL;
    std::string destDll = joinPath(joinPath(joinPath(joinPath(joinPath(joinPath(joinPath(joinPath(prefix, "drive_c"), "users"), user), "AppData"), "Local"), "DexPatch"), "dexpatch"), PATCH_DLL);
    std::string destHelper = joinPath(joinPath(prefix, "drive_c"), HELPER_EXE);
    std::string err;
    if (!copyFileDex(patch, destDll, err) || !copyFileDex(helper, destHelper, err)) {
        std::cout << "Could not copy the DexPatch files into the Proton prefix: " << err << "\n";
        return 1;
    }
    std::map<std::string, std::string> env = game->env;
    std::vector<std::string> removed;
    for (const auto &key : CLEAR_ENV) {
        if (env.count(key)) removed.push_back(key);
        env.erase(key);
    }
    env["WINEPREFIX"] = prefix;
    env["WINEDEBUG"] = "-all";
    wineHostEnv(env, game->wine);
    std::vector<std::string> cmd = {game->wine, "C:\\DexHelper.exe", "inject", winDll};
    std::cout << "Game: " << (!game->exe.empty() ? game->exe : game->cmdline) << "\n";
    std::cout << "Proton wine: " << game->wine << "\n";
    std::cout << "Prefix: " << prefix << "\n";
    std::cout << "DexPatch: " << patch << "\n";
    if (std::find(removed.begin(), removed.end(), "LD_PRELOAD") != removed.end() ||
        std::find(removed.begin(), removed.end(), "LD_AUDIT") != removed.end()) {
        std::cout << "The helper starts without LD_PRELOAD (the game's preload\n";
        std::cout << "libraries need a newer glibc than sabyOS has).\n";
    }
    std::cout << "Loading DexPatch into the game...\n";
    RunResult r = runCapture(cmd, TIMEOUT, joinPath(prefix, "drive_c"), &env, {}, true);
    if (!r.started) {
        std::cout << "Could not start DexHelper with " << game->wine << ": fork failed\n";
        return 1;
    }
    if (r.timedOut) {
        std::cout << "DexHelper did not finish in " << TIMEOUT << " seconds.\n";
        return 1;
    }
    if (r.rc == 127) {
        std::cout << "Could not start DexHelper with " << game->wine << ": not found\n";
        return 1;
    }
    std::vector<std::string> messages;
    bool sawResult = false, result = false;
    parseProtocol(r.out, &messages, sawResult, result);
    if (sawResult && result) {
        std::cout << "DexPatch is loaded. Tab opens the menu in the game.\n";
        return 0;
    }
    if (sawResult) {
        std::cout << "DexHelper could not load DexPatch (result no).\n";
    } else {
        std::cout << "DexHelper stopped before it finished (exit code " << r.rc << ").\n";
    }
    size_t start = messages.size() > 8 ? messages.size() - 8 : 0;
    for (size_t i = start; i < messages.size(); ++i) std::cout << "  " << messages[i] << "\n";
    std::string errTrim = trim(r.err);
    if (!errTrim.empty()) {
        auto lines = splitLines(errTrim);
        size_t es = lines.size() > 4 ? lines.size() - 4 : 0;
        for (size_t i = es; i < lines.size(); ++i) std::cout << "  " << lines[i] << "\n";
    }
    return 1;
}

static const char *HELP =
    "sabyOS LOCKDOWN Protocol DexPatch injection (Hotfix 36).\n"
    "\n"
    "Usage:\n"
    "  sabyos-lockdown-dexpatch            Inject DexPatch into the running game\n"
    "  sabyos-lockdown-dexpatch status     JSON report\n"
    "  sabyos-lockdown-dexpatch help       Show this text\n"
    "SABYOS_ROOT, SABYOS_PROC, SABYOS_DEXHELPER_EXE and SABYOS_DEXPATCH_DLL are\n"
    "used by host tests only.\n";

int main(int argc, char **argv) {
    PREFIX = rootStrip(envStr("SABYOS_ROOT"));
    PROC = envStr("SABYOS_PROC");
    if (PROC.empty()) PROC = "/proc";
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    if (args.empty() || args == std::vector<std::string>{"inject"}) return cmdInject();
    if (args == std::vector<std::string>{"status"}) {
        std::cout << jsonDump(statusJson()) << "\n";
        return 0;
    }
    if (!args.empty() && (args[0] == "help" || args[0] == "-h" || args[0] == "--help")) {
        std::cout << HELP;
        return 0;
    }
    std::cout << "Usage: sabyos-lockdown-dexpatch [status | help]\n";
    return 2;
}
