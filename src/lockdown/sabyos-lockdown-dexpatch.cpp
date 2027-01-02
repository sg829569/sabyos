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
    // Find the Proton "files" directory above the wine binary. The binary
    // can be files/bin/wine or files/lib/wine/x86_64-unix/wine.
    std::string files = dirName(wine);
    bool found = false;
    for (int i = 0; i < 5 && !files.empty() && files != "/"; ++i) {
        if (isDir(joinPath(joinPath(files, "lib"), "wine")) ||
            isDir(joinPath(joinPath(files, "lib64"), "wine")) ||
            isDir(joinPath(files, "lib"))) {
            found = true;
            break;
        }
        std::string up = dirName(files);
        if (up.empty() || up == files) break;
        files = up;
    }
    if (!found) files.clear();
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

// --- Steam Linux Runtime support (Hotfix 70) -------------------------------
// Proton 11 and newer need updating glibc libraries from their Steam Linux
// Runtime (Steam Linux Runtime 4 has glibc 2.41). sabyOS is Debian 12 (glibc
// 2.36), so Proton's wine cannot start directly on the host. DexHelper must
// run inside the same Steam Linux Runtime container as the running game.

struct RuntimeInfo {
    std::string dir, entry, name;
    int rank = 0; // 3 = Steam Linux Runtime 4, 2 = sniper, 1 = soldier, 0 = other
};

struct ProtonPlan {
    std::string protonDir, protonScript;
    int major = 0;
    std::vector<std::string> roots;
    RuntimeInfo runtime;
};

static std::string findProtonScript(const std::string &wine, std::string &protonDir) {
    protonDir.clear();
    std::string forced = rootStrip(envStr("SABYOS_DEX_PROTON"));
    if (!forced.empty()) {
        std::string script = isDir(forced) ? joinPath(forced, "proton") : forced;
        if (isFile(script)) {
            protonDir = dirName(script);
            return script;
        }
    }
    std::string dir = dirName(wine);
    for (int i = 0; i < 8 && !dir.empty(); ++i) {
        std::string script = joinPath(dir, "proton");
        if (isFile(script) && ::access(script.c_str(), X_OK) == 0) {
            protonDir = dir;
            return script;
        }
        if (dir == "/") break;
        std::string up = dirName(dir);
        if (up.empty() || up == dir) break;
        dir = up;
    }
    return "";
}

static void addSteamRoot(std::vector<std::string> &roots, const std::string &dir) {
    if (dir.empty() || !isDir(joinPath(dir, "steamapps"))) return;
    std::string real = realPathOf(dir);
    if (real.empty()) real = dir;
    if (std::find(roots.begin(), roots.end(), real) == roots.end()) roots.push_back(real);
}

static std::string rootBefore(const std::string &path, const std::string &marker) {
    size_t pos = path.find(marker);
    if (pos == std::string::npos) return "";
    return path.substr(0, pos);
}

static std::vector<std::string> steamRoots(const ProcInfo &game, const std::string &protonDir) {
    std::vector<std::string> roots;
    auto it = game.env.find("STEAM_COMPAT_CLIENT_INSTALL_PATH");
    if (it != game.env.end()) addSteamRoot(roots, it->second);
    it = game.env.find("STEAM_COMPAT_LIBRARY_PATHS");
    if (it != game.env.end()) {
        const std::string &list = it->second;
        size_t start = 0;
        while (start <= list.size()) {
            size_t sep = list.find(':', start);
            std::string part = list.substr(start, sep == std::string::npos ? std::string::npos : sep - start);
            if (endsWith(part, "/steamapps")) part = part.substr(0, part.size() - 10);
            addSteamRoot(roots, part);
            if (sep == std::string::npos) break;
            start = sep + 1;
        }
    }
    auto fromPath = [&](const std::string &path) {
        std::string r = rootBefore(path, "/steamapps/");
        if (!r.empty()) addSteamRoot(roots, r);
    };
    it = game.env.find("STEAM_COMPAT_INSTALL_PATH");
    if (it != game.env.end()) fromPath(it->second);
    it = game.env.find("STEAM_COMPAT_DATA_PATH");
    if (it != game.env.end()) fromPath(it->second);
    fromPath(game.prefix);
    if (!protonDir.empty()) {
        std::string common = dirName(protonDir);
        if (baseName(common) == "common")
            fromPath(joinPath(dirName(common), "game.exe"));
    }
    for (const auto &home : homeDirs(PREFIX)) {
        for (const auto &rel : steamRels()) addSteamRoot(roots, joinPath(home, rel));
    }
    return roots;
}

static void addRuntime(std::vector<RuntimeInfo> &out, const std::string &dir) {
    if (dir.empty() || !isDir(dir)) return;
    std::string entry = joinPath(dir, "_v2-entry-point");
    if (!isFile(entry) || ::access(entry.c_str(), X_OK) != 0) return;
    std::string low = lower(baseName(dir));
    RuntimeInfo r;
    r.dir = dir;
    r.entry = entry;
    if (contains(low, "sniper")) { r.name = "sniper"; r.rank = 2; }
    else if (contains(low, "soldier")) { r.name = "soldier"; r.rank = 1; }
    else if (contains(low, "_4") || contains(low, "runtime4") || contains(low, "steamrt4")) {
        r.name = "Steam Linux Runtime 4";
        r.rank = 3;
    } else {
        r.name = baseName(dir);
        r.rank = 0;
    }
    for (const auto &e : out) if (e.entry == r.entry) return;
    out.push_back(r);
}

static std::vector<RuntimeInfo> findRuntimes(const ProcInfo &game, const std::vector<std::string> &roots,
                                             const std::string &protonDir) {
    std::vector<RuntimeInfo> out;
    std::string forced = rootStrip(envStr("SABYOS_DEX_RUNTIME"));
    if (!forced.empty()) addRuntime(out, forced);
    auto it = game.env.find("STEAM_COMPAT_TOOL_PATHS");
    if (it != game.env.end()) {
        const std::string &list = it->second;
        size_t start = 0;
        while (start <= list.size()) {
            size_t sep = list.find(':', start);
            std::string part = list.substr(start, sep == std::string::npos ? std::string::npos : sep - start);
            if (!part.empty() && isFile(joinPath(part, "_v2-entry-point"))) addRuntime(out, part);
            if (sep == std::string::npos) break;
            start = sep + 1;
        }
    }
    auto scan = [&](const std::string &common) {
        for (const auto &name : listDir(common)) {
            if (!startsWith(lower(name), "steamlinuxruntime")) continue;
            addRuntime(out, joinPath(common, name));
        }
    };
    for (const auto &root : roots) scan(joinPath(joinPath(root, "steamapps"), "common"));
    if (!protonDir.empty()) scan(dirName(protonDir));
    return out;
}

static int protonMajorVersion(const std::string &protonDir) {
    if (protonDir.empty()) return 0;
    auto parse = [](const std::string &raw) -> int {
        std::string s = lower(raw);
        size_t p = s.find("proton");
        if (p == std::string::npos) return 0;
        size_t i = p + 6;
        while (i < s.size() && (s[i] == ' ' || s[i] == '-' || s[i] == '_' || s[i] == 'v')) ++i;
        int v = 0;
        bool any = false;
        while (i < s.size() && std::isdigit((unsigned char)s[i])) {
            v = v * 10 + (s[i] - '0');
            any = true;
            ++i;
        }
        if (any) return v;
        if (contains(s, "experimental")) return 11;
        return 0;
    };
    int v = parse(baseName(protonDir));
    if (v == 0) {
        std::string ver;
        if (readFile(joinPath(protonDir, "version"), ver)) v = parse(ver);
    }
    return v;
}

static RuntimeInfo pickRuntime(const std::vector<RuntimeInfo> &runtimes, int major) {
    RuntimeInfo best;
    best.rank = -1;
    for (const auto &r : runtimes) {
        // Proton 11 and newer need Steam Linux Runtime 4. Proton 8-10 use
        // sniper and Proton 5-7 use soldier. Other runtimes stay as fallback.
        int score = 0;
        if (major >= 11) {
            score = r.rank == 3 ? 6 : (r.rank == 2 ? 5 : (r.rank == 1 ? 4 : 0));
        } else if (major >= 8) {
            score = r.rank == 2 ? 6 : (r.rank == 3 ? 5 : (r.rank == 1 ? 4 : 0));
        } else if (major >= 5) {
            score = r.rank == 1 ? 6 : (r.rank == 2 ? 5 : (r.rank == 3 ? 4 : 0));
        } else {
            score = r.rank == 3 ? 6 : (r.rank == 2 ? 5 : (r.rank == 1 ? 4 : 0));
        }
        if (score > best.rank) {
            best = r;
            best.rank = score;
        }
    }
    return best;
}

static ProtonPlan planProton(const ProcInfo &game) {
    ProtonPlan plan;
    plan.protonScript = findProtonScript(game.wine, plan.protonDir);
    plan.major = protonMajorVersion(plan.protonDir);
    plan.roots = steamRoots(game, plan.protonDir);
    plan.runtime = pickRuntime(findRuntimes(game, plan.roots, plan.protonDir), plan.major);
    return plan;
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
    ProtonPlan plan;
    if (game) plan = planProton(*game);
    root.set("proton", game && !plan.protonDir.empty() ? Json::str(plan.protonDir) : Json::null());
    root.set("proton_major", game ? Json::integer(plan.major) : Json::null());
    root.set("proton_script", game && !plan.protonScript.empty() ? Json::str(plan.protonScript) : Json::null());
    root.set("runtime", game && !plan.runtime.entry.empty() ? Json::str(plan.runtime.name) : Json::null());
    root.set("runtime_entry", game && !plan.runtime.entry.empty() ? Json::str(plan.runtime.entry) : Json::null());
    root.set("container", Json::boolean(game && !plan.runtime.entry.empty() && !plan.protonScript.empty()));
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
    ProtonPlan plan = planProton(*game);
    bool container = !plan.runtime.entry.empty() && !plan.protonScript.empty();
    std::vector<std::string> cmd;
    std::map<std::string, std::string> env;
    std::vector<std::string> unset;
    bool clearEnv = false;
    const std::string cwd = joinPath(prefix, "drive_c");
    if (container) {
        // Hotfix 70: start DexHelper through Proton's runinprefix verb inside
        // the Steam Linux Runtime container. The host (Debian 12, glibc
        // 2.36) cannot load Proton 11 wine (needs glibc 2.38 or newer).
        static const char *keep[] = {
            "STEAM_COMPAT_CLIENT_INSTALL_PATH", "STEAM_COMPAT_DATA_PATH",
            "STEAM_COMPAT_INSTALL_PATH", "STEAM_COMPAT_SHADER_PATH",
            "STEAM_COMPAT_MOUNTS", "STEAM_COMPAT_LIBRARY_PATHS",
            "STEAM_COMPAT_CONFIG", "SteamAppId", "SteamGameId", "SteamClientLaunch"};
        for (const char *k : keep) {
            auto it = game->env.find(k);
            if (it != game->env.end() && !it->second.empty()) env[k] = it->second;
        }
        env["STEAM_COMPAT_PROTON"] = "1";
        env["STEAM_COMPAT_APP_ID"] = APPID;
        env["STEAM_COMPAT_TOOL_PATHS"] = plan.protonDir + ":" + plan.runtime.dir;
        if (!env.count("SteamAppId")) env["SteamAppId"] = APPID;
        if (!env.count("SteamGameId")) env["SteamGameId"] = APPID;
        if (!env.count("SteamClientLaunch")) env["SteamClientLaunch"] = "1";
        std::string root;
        for (const auto &r : plan.roots) {
            if (startsWith(plan.runtime.dir, r + "/")) { root = r; break; }
        }
        if (root.empty() && !plan.roots.empty()) root = plan.roots.front();
        if (!root.empty()) {
            std::string steamapps = joinPath(root, "steamapps");
            if (!env.count("STEAM_COMPAT_CLIENT_INSTALL_PATH"))
                env["STEAM_COMPAT_CLIENT_INSTALL_PATH"] = root;
            if (!env.count("STEAM_COMPAT_DATA_PATH"))
                env["STEAM_COMPAT_DATA_PATH"] = joinPath(steamapps, std::string("compatdata/") + APPID);
            if (!env.count("STEAM_COMPAT_SHADER_PATH"))
                env["STEAM_COMPAT_SHADER_PATH"] = joinPath(steamapps, std::string("shadercache/") + APPID);
        }
        if (!env.count("STEAM_COMPAT_DATA_PATH"))
            env["STEAM_COMPAT_DATA_PATH"] = dirName(prefix);
        if (!env.count("STEAM_COMPAT_LIBRARY_PATHS")) {
            std::string libs;
            for (const auto &r : plan.roots) {
                if (!libs.empty()) libs += ":";
                libs += joinPath(r, "steamapps");
            }
            if (!libs.empty()) env["STEAM_COMPAT_LIBRARY_PATHS"] = libs;
        }
        env["WINEPREFIX"] = prefix;
        env["WINEDEBUG"] = "-all";
        env["PROTON_LOG"] = "0";
        unset = {"LD_PRELOAD", "LD_AUDIT", "WINESERVERSOCKET", "TEMP", "TMP", "TMPDIR",
                 "PRESSURE_VESSEL_RUNTIME_BASE", "PRESSURE_VESSEL_RUNTIME",
                 "PRESSURE_VESSEL_VARIABLE_DIR"};
        cmd = {plan.runtime.entry, "--verb=waitforexitandrun", "--", plan.protonScript,
               "runinprefix", "C:\\DexHelper.exe", "inject", winDll};
    } else {
        env = game->env;
        std::vector<std::string> removed;
        for (const auto &key : CLEAR_ENV) {
            if (env.count(key)) removed.push_back(key);
            env.erase(key);
        }
        env["WINEPREFIX"] = prefix;
        env["WINEDEBUG"] = "-all";
        wineHostEnv(env, game->wine);
        clearEnv = true;
        cmd = {game->wine, "C:\\DexHelper.exe", "inject", winDll};
        if (std::find(removed.begin(), removed.end(), "LD_PRELOAD") != removed.end() ||
            std::find(removed.begin(), removed.end(), "LD_AUDIT") != removed.end()) {
            std::cout << "The helper starts without LD_PRELOAD (the game's preload\n";
            std::cout << "libraries need a newer glibc than sabyOS has).\n";
        }
    }
    std::cout << "Game: " << (!game->exe.empty() ? game->exe : game->cmdline) << "\n";
    std::cout << "Proton wine: " << game->wine << "\n";
    if (!plan.protonDir.empty()) std::cout << "Proton: " << plan.protonDir << "\n";
    if (container) {
        std::cout << "Steam Linux Runtime: " << plan.runtime.name << " (" << plan.runtime.dir << ")\n";
        std::cout << "DexHelper runs inside the Steam Linux Runtime container (Proton "
                  << plan.major << " libraries).\n";
    } else {
        std::cout << "Steam Linux Runtime: not found; running Proton wine directly\n";
    }
    std::cout << "Prefix: " << prefix << "\n";
    std::cout << "DexPatch: " << patch << "\n";
    std::cout << "Loading DexPatch into the game...\n";
    RunResult r = runCapture(cmd, TIMEOUT, cwd, &env, unset, clearEnv);
    const std::string &startedWith = container ? plan.runtime.entry : game->wine;
    if (!r.started) {
        std::cout << "Could not start DexHelper with " << startedWith << ": fork failed\n";
        return 1;
    }
    if (r.timedOut) {
        std::cout << "DexHelper did not finish in " << TIMEOUT << " seconds.\n";
        return 1;
    }
    if (r.rc == 127) {
        std::cout << "Could not start DexHelper with " << startedWith << ": not found\n";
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
    "sabyOS LOCKDOWN Protocol DexPatch injection (Hotfix 36, Hotfix 70).\n"
    "\n"
    "Usage:\n"
    "  sabyos-lockdown-dexpatch            Inject DexPatch into the running game\n"
    "  sabyos-lockdown-dexpatch status     JSON report\n"
    "  sabyos-lockdown-dexpatch help       Show this text\n"
    "Hotfix 70: DexHelper starts inside the game's Steam Linux Runtime\n"
    "(Steam Linux Runtime 4 for Proton 11 and newer), so Proton 11 wine works\n"
    "on sabyOS (Debian 12).\n"
    "SABYOS_ROOT, SABYOS_PROC, SABYOS_DEXHELPER_EXE, SABYOS_DEXPATCH_DLL,\n"
    "SABYOS_DEX_PROTON and SABYOS_DEX_RUNTIME are used by host tests only.\n";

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
