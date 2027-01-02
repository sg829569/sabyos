// sabyOS LOCKDOWN Protocol UE4SS support - C++17, no Python.
// Installs the pinned UE4SS build (or a user ZIP) into LOCKDOWN Protocol
// Win64 folders, applies the guarded built-in Lua scripts, and sets the
// Proton dwmapi override (Hotfix 35, 37).
#include "common.h"
#include <sys/file.h>

using namespace saby;

static const char *APPID = "2780980";
static const char *GAME_NAME = "LOCKDOWN Protocol";
static const char *UE4SS_VERSION = "v3.0.1-1012-gc838a8ac";
static const char *ZIP_NAME = "UE4SS_v3.0.1-1012-gc838a8ac.zip";
static const char *ZIP_SHA256 = "4cbb48e18d5d7d920df7c742a871749b725116241b7b9e33788e191e891a73ff";
static const long long ZIP_SIZE = 7181826;
static const char *ZIP_URL =
    "https://raw.githubusercontent.com/sg829569/sabyos/main/extras/ue4ss/UE4SS_v3.0.1-1012-gc838a8ac.zip";
static const char *CACHE_DIR = "/var/lib/sabyos/lockdown-ue4ss";
static const char *LOG_PATH = "/var/log/sabyos-lockdown-ue4ss.log";
static const char *LOCK_PATH = "/run/lock/sabyos-lockdown-ue4ss.lock";
static const char *WIN64_PARTS[] = {"LockdownProtocol", "Binaries", "Win64"};
static const char *DWMAPI_FILE = "dwmapi.dll";
static const char *MARKER_FILE = "ue4ss/sabyos-lockdown-ue4ss.txt";
static const char *OFF_FILE = "ue4ss.sabyos-off";
static const char *BACKUP_SUFFIX = ".sabyos-backup";
static const char *REG_STATE_SUFFIX = ".sabyos-ue4ss-state";
static const char *OVERRIDE_VALUE = "native,builtin";
static const char *REG_SECTION = "Software\\\\Wine\\\\DllOverrides";
static const char *LUA_FIX_VERSION = "1";

static const std::map<std::string, std::string> CORE_SHA256 = {
    {"dwmapi.dll", "cfbd121b9e464b3ff35baba0f065d860aaffa7eb90f703748cd8e5b7730fa97e"},
    {"ue4ss/ue4ss.dll", "d0107f63e567313cb6a15c505b5db2bdba38130964a04e019bda7611c6178022"},
};

static const std::vector<std::string> UE4SS_FILES = {
    "dwmapi.dll",
    "ue4ss/LICENSE",
    "ue4ss/UE4SS-settings.ini",
    "ue4ss/UE4SS.dll",
    "ue4ss/Mods/mods.json",
    "ue4ss/Mods/mods.txt",
    "ue4ss/Mods/BPML_GenericFunctions/Scripts/main.lua",
    "ue4ss/Mods/BPModLoaderMod/load_order.txt",
    "ue4ss/Mods/BPModLoaderMod/Scripts/main.lua",
    "ue4ss/Mods/CheatManagerEnablerMod/Scripts/main.lua",
    "ue4ss/Mods/ConsoleCommandsMod/Scripts/dump_object.lua",
    "ue4ss/Mods/ConsoleCommandsMod/Scripts/main.lua",
    "ue4ss/Mods/ConsoleCommandsMod/Scripts/set.lua",
    "ue4ss/Mods/ConsoleCommandsMod/Scripts/summon_unloaded_assets.lua",
    "ue4ss/Mods/ConsoleEnablerMod/Scripts/main.lua",
    "ue4ss/Mods/Keybinds/Scripts/main.lua",
    "ue4ss/Mods/LineTraceMod/Scripts/main.lua",
    "ue4ss/Mods/shared/UEHelpers/UEHelpers.lua",
    "ue4ss/Mods/SplitScreenMod/Scripts/main.lua",
};

static const std::vector<std::pair<std::string, std::string>> LUA_FIXES = {
#include "lua_fixes.inc"
};

static std::string PREFIX;
static int LOCK_FD = -1;

static std::string rootPath(const std::string &path) { return PREFIX + path; }

static void logLine(const std::string &text) {
    std::string path = rootPath(LOG_PATH);
    makeDirs(dirName(path));
    std::ofstream out(path, std::ios::binary | std::ios::app);
    if (out) out << nowLocal() << " " << text << "\n";
}

// 0 = locked, 1 = unavailable (None), 2 = busy (False)
static int lockTake() {
    if (LOCK_FD >= 0) return 0;
    std::string path = rootPath(LOCK_PATH);
    std::string dir = dirName(path);
    if (!isDir(dir)) {
        if (!makeDirs(dir)) return 1;
    }
    int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return 1;
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        int e = errno;
        ::close(fd);
        return e == EWOULDBLOCK ? 2 : 1;
    }
    LOCK_FD = fd;
    return 0;
}

static std::string regUnescape(const std::string &value) {
    std::string out;
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 1 < value.size()) {
            out += value[i + 1];
            ++i;
        } else {
            out += value[i];
        }
    }
    return out;
}

struct RegMatch {
    std::string g1, g2, g3, g4, g5;
};

static bool parseRegLine(const std::string &line, RegMatch &m) {
    size_t i = 0, n = line.size();
    size_t ws = i;
    while (i < n && std::isspace((unsigned char)line[i])) ++i;
    m.g1 = line.substr(ws, i - ws);
    if (i >= n || line[i] != '"') return false;
    ++i;
    size_t ks = i;
    bool closed = false;
    while (i < n) {
        if (line[i] == '\\' && i + 1 < n) { i += 2; continue; }
        if (line[i] == '"') { m.g2 = line.substr(ks, i - ks); ++i; closed = true; break; }
        ++i;
    }
    if (!closed) return false;
    size_t eqs = i;
    while (i < n && std::isspace((unsigned char)line[i])) ++i;
    if (i >= n || line[i] != '=') return false;
    ++i;
    while (i < n && std::isspace((unsigned char)line[i])) ++i;
    m.g3 = line.substr(eqs, i - eqs);
    if (i >= n || line[i] != '"') return false;
    ++i;
    size_t vs = i;
    closed = false;
    while (i < n) {
        if (line[i] == '\\' && i + 1 < n) { i += 2; continue; }
        if (line[i] == '"') { m.g4 = line.substr(vs, i - vs); ++i; closed = true; break; }
        ++i;
    }
    if (!closed) return false;
    m.g5 = line.substr(i);
    return true;
}

static std::map<std::string, std::string> regDwmapiEntries(const std::string &text) {
    std::map<std::string, std::string> entries;
    std::string section;
    for (const auto &raw : splitLines(text)) {
        std::string s = trim(raw);
        if (!s.empty() && s[0] == '[' && s.find(']') != std::string::npos) {
            size_t end = s.find(']');
            section = lower(trim(s.substr(1, end - 1)));
            continue;
        }
        if (section != lower(REG_SECTION) || s.find('=') == std::string::npos) continue;
        RegMatch m;
        if (!parseRegLine(raw, m)) continue;
        std::string key = regUnescape(m.g2);
        std::string k = key;
        while (!k.empty() && k[0] == '*') k.erase(k.begin());
        std::string kl = lower(k);
        if (kl == "dwmapi" || kl == "dwmapi.dll")
            entries[key] = regUnescape(m.g4);
    }
    return entries;
}

static bool regSection(const std::vector<std::string> &lines, const std::string &section,
                       int &secIdx, int &secEnd) {
    std::string target = lower(section);
    for (size_t i = 0; i < lines.size(); ++i) {
        std::string s = trim(lines[i]);
        if (!s.empty() && s[0] == '[' && s.find(']') != std::string::npos) {
            size_t end = s.find(']');
            std::string name = lower(trim(s.substr(1, end - 1)));
            if (name == target) {
                size_t j = i + 1;
                while (j < lines.size()) {
                    std::string sj = trim(lines[j]);
                    if (!sj.empty() && sj[0] == '[') break;
                    ++j;
                }
                secIdx = (int)i;
                secEnd = (int)j;
                return true;
            }
        }
    }
    secIdx = secEnd = -1;
    return false;
}

struct RegState {
    bool valid = false;
    bool addedSection = false;
    std::vector<std::string> added;
    std::map<std::string, std::string> changed;
    std::string time;
};

static std::string setDwmapiOverride(const std::string &text, const std::string &value,
                                     RegState &state) {
    state = RegState();
    std::string nl = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    auto lines = splitLines(text);
    int secIdx = -1, secEnd = -1;
    regSection(lines, REG_SECTION, secIdx, secEnd);
    if (secIdx < 0) {
        std::string body = text;
        if (!body.empty() && !endsWith(body, nl)) body += nl;
        if (!body.empty() && !endsWith(body, nl + nl)) body += nl;
        body += "[" + std::string(REG_SECTION) + "] " + std::to_string((long long)std::time(nullptr)) +
                nl + "\"*dwmapi\"=\"" + value + "\"" + nl;
        state.valid = true;
        state.addedSection = true;
        state.added.push_back("*dwmapi");
        return body;
    }
    auto out = lines;
    int found = 0;
    bool changed = false;
    for (int k = secIdx + 1; k < secEnd; ++k) {
        RegMatch m;
        if (!parseRegLine(out[(size_t)k], m)) continue;
        std::string key = regUnescape(m.g2);
        std::string stripped = key;
        while (!stripped.empty() && stripped[0] == '*') stripped.erase(stripped.begin());
        std::string kl = lower(stripped);
        if (kl != "dwmapi" && kl != "dwmapi.dll") continue;
        ++found;
        std::string old = regUnescape(m.g4);
        if (old == value) continue;
        state.changed[key] = old;
        out[(size_t)k] = m.g1 + "\"" + m.g2 + "\"" + m.g3 + "\"" + value + "\"" + m.g5;
        changed = true;
    }
    if (found == 0) {
        out.insert(out.begin() + secIdx + 1, "\"*dwmapi\"=\"" + value + "\"");
        state.added.push_back("*dwmapi");
        changed = true;
    }
    if (!changed) { state = RegState(); return text; }
    std::string nw = joinLines(out, nl);
    if (endsWith(text, nl) && !endsWith(nw, nl)) nw += nl;
    state.valid = true;
    return nw;
}

static std::string restoreDwmapiOverride(const std::string &text, const RegState &state,
                                         const std::string &value) {
    std::string nl = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    auto lines = splitLines(text);
    int secIdx = -1, secEnd = -1;
    if (!regSection(lines, REG_SECTION, secIdx, secEnd)) return text;
    std::set<std::string> drop;
    for (const auto &a : state.added) drop.insert(lower(a));
    std::map<std::string, std::string> restore;
    for (const auto &kv : state.changed) restore[lower(kv.first)] = kv.second;
    std::vector<std::string> out;
    for (int k = 0; k < (int)lines.size(); ++k) {
        std::string raw = lines[(size_t)k];
        if (k > secIdx && k < secEnd) {
            RegMatch m;
            if (parseRegLine(raw, m)) {
                std::string key = regUnescape(m.g2);
                std::string low = lower(key);
                std::string cur = regUnescape(m.g4);
                if (drop.count(low) && cur == value) continue;
                auto it = restore.find(low);
                if (it != restore.end() && cur == value) {
                    raw = m.g1 + "\"" + m.g2 + "\"" + m.g3 + "\"" + it->second + "\"" + m.g5;
                    restore.erase(it);
                }
            }
        }
        out.push_back(raw);
    }
    if (state.addedSection) {
        std::vector<std::string> kept;
        size_t k = 0;
        while (k < out.size()) {
            std::string s = trim(out[k]);
            if (!s.empty() && s[0] == '[' && s.find(']') != std::string::npos) {
                size_t end = s.find(']');
                if (lower(trim(s.substr(1, end - 1))) == lower(REG_SECTION)) {
                    size_t j = k + 1;
                    while (j < out.size()) {
                        std::string sj = trim(out[j]);
                        if (!sj.empty() && sj[0] == '[') break;
                        ++j;
                    }
                    bool content = false;
                    for (size_t x = k + 1; x < j; ++x) {
                        std::string sx = trim(out[x]);
                        if (!sx.empty() && sx[0] != '#') { content = true; break; }
                    }
                    if (!content) { k = j; continue; }
                }
            }
            kept.push_back(out[k]);
            ++k;
        }
        out = kept;
    }
    std::string nw = joinLines(out, nl);
    if (endsWith(text, nl) && !endsWith(nw, nl)) nw += nl;
    return nw;
}

static Json stateToJson(const RegState &state) {
    Json j = Json::object();
    j.set("added_section", Json::boolean(state.addedSection));
    Json added = Json::array();
    for (const auto &a : state.added) added.push(Json::str(a));
    j.set("added", added);
    Json changed = Json::object();
    for (const auto &kv : state.changed) changed.set(kv.first, Json::str(kv.second));
    j.set("changed", changed);
    j.set("time", Json::str(state.time));
    return j;
}

static bool jsonToState(const Json &j, RegState &state) {
    if (j.type != Json::OBJ) return false;
    state = RegState();
    if (const Json *v = j.get("added_section")) state.addedSection = v->type == Json::BOOL && v->b;
    if (const Json *v = j.get("added")) {
        if (v->type != Json::ARR) return false;
        for (const auto &x : v->a) {
            if (x.type != Json::STR) return false;
            state.added.push_back(x.s);
        }
    }
    if (const Json *v = j.get("changed")) {
        if (v->type != Json::OBJ) return false;
        for (const auto &kv : v->o) {
            if (kv.second.type != Json::STR) return false;
            state.changed[kv.first] = kv.second.s;
        }
    }
    return true;
}

struct Install {
    std::string home, library, game, win64;
    Owner owner;
};

struct Prefix {
    std::string prefix, user_reg;
    bool exists = false;
};

struct Collection {
    std::vector<std::string> homes, libraries;
    std::vector<Install> installs;
    std::vector<Prefix> prefixes;
    std::string launchOptions;
};

static std::string ciChild(const std::string &directory, const std::string &name) {
    std::string exact = joinPath(directory, name);
    if (pathExists(exact)) return exact;
    for (const auto &entry : listDir(directory)) {
        if (lower(entry) == lower(name)) return joinPath(directory, entry);
    }
    return "";
}

static std::string findWin64(const std::string &game) {
    std::string cur = game;
    for (const char *part : WIN64_PARTS) {
        std::string nxt = ciChild(cur, part);
        if (nxt.empty() || !isDir(nxt)) return "";
        cur = nxt;
    }
    return cur;
}

static std::vector<std::string> launchDwmapiValues(const std::string &options) {
    std::vector<std::string> out;
    std::string s = options;
    for (size_t i = 0; i < s.size(); ++i) {
        // (?<![A-Za-z0-9_])dwmapi(?:\.dll)?=([A-Za-z,]+), case-insensitive
        if (i > 0) {
            char prev = s[i - 1];
            if (std::isalnum((unsigned char)prev) || prev == '_') continue;
        }
        if (i + 6 > s.size()) continue;
        if (lower(s.substr(i, 6)) != "dwmapi") continue;
        size_t j = i + 6;
        if (j + 4 <= s.size() && lower(s.substr(j, 4)) == ".dll") j += 4;
        if (j >= s.size() || s[j] != '=') continue;
        ++j;
        size_t start = j;
        while (j < s.size() && (std::isalpha((unsigned char)s[j]) || s[j] == ',')) ++j;
        if (j > start) {
            out.push_back(lower(s.substr(start, j - start)));
            i = j - 1;
        }
    }
    return out;
}

static int launchDwmapiOk(const std::string &options) {
    auto values = launchDwmapiValues(options);
    if (values.empty()) return -1;
    for (const auto &value : values) {
        bool hasN = false, hasB = false;
        size_t start = 0;
        while (start <= value.size()) {
            size_t comma = value.find(',', start);
            std::string part = value.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
            if (part == "n") hasN = true;
            if (part == "b") hasB = true;
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
        if (hasN && hasB) return 1;
    }
    return 0;
}

static Collection collect() {
    Collection coll;
    coll.homes = homeDirs(PREFIX);
    std::set<std::string> seenLibs, seenW64, seenPfx;
    for (const auto &home : coll.homes) {
        Owner owner = ownerOf(home);
        for (const auto &library : steamLibraries(home)) {
            if (!seenLibs.count(library)) {
                seenLibs.insert(library);
                coll.libraries.push_back(library);
            }
            std::string common = joinPath(library, "common");
            for (const auto &name : listDir(common)) {
                std::string low = lower(trim(name));
                if (!contains(low, "lockdown") || !contains(low, "protocol")) continue;
                std::string game = joinPath(common, name);
                if (!isDir(game)) continue;
                std::string win64 = findWin64(game);
                if (win64.empty()) continue;
                std::string real = realPathOf(win64);
                if (seenW64.count(real)) continue;
                seenW64.insert(real);
                Install inst;
                inst.home = home;
                inst.library = library;
                inst.game = game;
                inst.win64 = win64;
                inst.owner = owner;
                coll.installs.push_back(inst);
            }
        }
    }
    for (const auto &library : coll.libraries) {
        std::string pfx = joinPath(joinPath(joinPath(library, "compatdata"), APPID), "pfx");
        if (seenPfx.count(pfx)) continue;
        seenPfx.insert(pfx);
        Prefix p;
        p.prefix = pfx;
        p.user_reg = joinPath(pfx, "user.reg");
        p.exists = isFile(p.user_reg);
        coll.prefixes.push_back(p);
    }
    coll.launchOptions = steamLaunchOptions(coll.homes, APPID);
    return coll;
}

static RegState applyPrefixOverride(const Prefix &prefix, std::string &action,
                                    std::map<std::string, std::string> &before,
                                    std::map<std::string, std::string> &after) {
    before.clear();
    after.clear();
    action = "missing";
    RegState state;
    if (!isFile(prefix.user_reg)) return state;
    std::string old;
    if (!readFile(prefix.user_reg, old)) { action = "error"; return state; }
    Owner owner = ownerOf(prefix.user_reg);
    int mode = fileMode(prefix.user_reg);
    before = regDwmapiEntries(old);
    std::string nw = setDwmapiOverride(old, OVERRIDE_VALUE, state);
    if (!state.valid) {
        action = "unchanged";
        after = before;
        return state;
    }
    state.time = nowLocal();
    if (!writeFileAtomic(prefix.user_reg, nw, owner, mode, true) ||
        !writeFileAtomic(prefix.user_reg + REG_STATE_SUFFIX,
                         jsonDump(stateToJson(state)) + "\n", owner, 0644, true)) {
        action = "error";
        return state;
    }
    action = "updated";
    after = regDwmapiEntries(nw);
    return state;
}

static std::string undoPrefixOverride(const Prefix &prefix, std::string &action) {
    action = "none";
    std::string statePath = prefix.user_reg + REG_STATE_SUFFIX;
    if (!isFile(prefix.user_reg) || !isFile(statePath)) return "";
    std::string text, stateText;
    if (!readFile(prefix.user_reg, text) || !readFile(statePath, stateText)) { action = "error"; return ""; }
    Json j;
    RegState state;
    if (!jsonParse(stateText, j) || !jsonToState(j, state)) { action = "error"; return ""; }
    std::string nw = restoreDwmapiOverride(text, state, OVERRIDE_VALUE);
    Owner owner = ownerOf(prefix.user_reg);
    int mode = fileMode(prefix.user_reg);
    if (nw != text) {
        if (!writeFileAtomic(prefix.user_reg, nw, owner, mode, true)) { action = "error"; return ""; }
    }
    ::unlink(statePath.c_str());
    action = "restored";
    return nw;
}

// --- UE4SS ZIP -----------------------------------------------------------
struct ZipEntry {
    std::string rel, raw;
};

struct Manifest {
    std::string path, name, sha256;
    long long size = 0;
    std::vector<ZipEntry> files;
    std::string dwmapi, ue4ssDll, settings;
    std::map<std::string, std::string> core;
};

struct Marker {
    bool exists = false;
    std::map<std::string, std::string> values;
    std::string get(const std::string &k) const {
        auto it = values.find(k);
        return it == values.end() ? "" : it->second;
    }
};

static std::vector<std::string> zipList(const std::string &zipPath, bool &badZip) {
    badZip = false;
    std::string tool = findTool("unzip");
    std::vector<std::string> names;
    if (tool.empty()) { badZip = true; return names; }
    RunResult r = runCapture({tool, "-Z", "-1", zipPath}, 60);
    if (r.rc != 0) { badZip = true; return names; }
    for (const auto &ln : splitLines(r.out)) {
        if (!ln.empty()) names.push_back(ln);
    }
    return names;
}

static bool zipRead(const std::string &zipPath, const std::string &entry, std::string &data) {
    std::string tool = findTool("unzip");
    if (tool.empty()) return false;
    RunResult r = runCapture({tool, "-p", zipPath, entry}, 60);
    if (r.rc != 0) return false;
    data = r.out;
    return true;
}

static bool zipManifest(const std::string &path, Manifest &m, std::string &err, bool &badZip) {
    badZip = false;
    m = Manifest();
    m.path = path;
    m.name = baseName(path);
    m.size = fileSize(path);
    if (!sha256File(path, m.sha256)) { err = "cannot read zip file"; return false; }
    auto rawNames = zipList(path, badZip);
    if (badZip) { err = "bad zip"; return false; }
    struct RawEntry { std::string raw, norm; std::vector<std::string> parts; };
    std::vector<RawEntry> entries;
    for (const auto &raw : rawNames) {
        std::string norm = raw;
        std::replace(norm.begin(), norm.end(), '\\', '/');
        if (endsWith(norm, "/")) continue; // directory
        std::vector<std::string> parts;
        std::string cur;
        for (size_t i = 0; i <= norm.size(); ++i) {
            char c = i < norm.size() ? norm[i] : '/';
            if (c == '/') {
                if (!cur.empty()) parts.push_back(cur);
                cur.clear();
            } else cur += c;
        }
        if ((!norm.empty() && norm[0] == '/') || parts.empty() ||
            std::find(parts.begin(), parts.end(), "..") != parts.end()) {
            err = "unsafe path in zip: " + norm;
            return false;
        }
        if (parts[0].find(':') != std::string::npos) {
            err = "unsafe path in zip: " + norm;
            return false;
        }
        entries.push_back({raw, norm, parts});
    }
    if (entries.empty()) { err = "the zip file is empty"; return false; }
    std::set<std::string> lows;
    for (const auto &e : entries) lows.insert(lower(e.norm));
    int strip = 0;
    if (!lows.count("dwmapi.dll")) {
        std::set<std::string> firsts;
        bool allNested = true;
        for (const auto &e : entries) {
            if (e.parts.size() > 1) firsts.insert(lower(e.parts[0]));
            else allNested = false;
        }
        if (firsts.size() == 1 && allNested) strip = 1;
    }
    std::map<std::string, std::string> mapping;
    std::map<std::string, std::string> rawByLow;
    for (const auto &e : entries) {
        std::vector<std::string> relParts;
        for (size_t i = (size_t)strip; i < e.parts.size(); ++i) relParts.push_back(e.parts[i]);
        std::string rel;
        for (size_t i = 0; i < relParts.size(); ++i) {
            if (i) rel += "/";
            rel += relParts[i];
        }
        std::string low = lower(rel);
        if (mapping.count(low)) { err = "duplicate path in zip: " + rel; return false; }
        mapping[low] = rel;
        rawByLow[low] = e.raw;
        m.files.push_back({rel, e.raw});
    }
    for (const std::string &need : {std::string("dwmapi.dll"), std::string("ue4ss/ue4ss.dll"),
                                    std::string("ue4ss/ue4ss-settings.ini")}) {
        if (!mapping.count(need)) { err = "not a UE4SS zip (missing " + need + ")"; return false; }
    }
    m.dwmapi = mapping["dwmapi.dll"];
    m.ue4ssDll = mapping["ue4ss/ue4ss.dll"];
    m.settings = mapping["ue4ss/ue4ss-settings.ini"];
    for (const std::string &need : {std::string("dwmapi.dll"), std::string("ue4ss/ue4ss.dll")}) {
        std::string data;
        if (!zipRead(path, rawByLow[need], data)) { err = "cannot read " + need + " from the zip"; return false; }
        m.core[need] = sha256BytesViaTemp(data);
    }
    return true;
}

static std::string userCacheZip() {
    std::string base = trim(envStr("XDG_CACHE_HOME"));
    if (base.empty() || base[0] != '/') {
        std::string home = envStr("HOME");
        base = home.empty() ? "" : joinPath(home, ".cache");
    }
    if (base.empty()) return "";
    return joinPath(joinPath(joinPath(base, "sabyos"), "lockdown-ue4ss"), ZIP_NAME);
}

static std::vector<std::string> cacheZips() {
    std::vector<std::string> paths{rootPath(joinPath(CACHE_DIR, ZIP_NAME))};
    std::string user = userCacheZip();
    if (!user.empty() && std::find(paths.begin(), paths.end(), user) == paths.end())
        paths.push_back(user);
    return paths;
}

static void dropTempZip(const std::string &zipPath) {
    if (zipPath.empty()) return;
    ::unlink(zipPath.c_str());
    std::string folder = dirName(zipPath);
    if (startsWith(baseName(folder), "sabyos-ue4ss-")) ::rmdir(folder.c_str());
}

static bool ensureZip(const std::string &explicitPath, std::string &zipPath, Manifest &manifest,
                      std::string &source, std::string &err) {
    if (!explicitPath.empty()) {
        if (!isFile(explicitPath)) { err = "zip file not found: " + explicitPath; return false; }
        bool badZip = false;
        if (!zipManifest(explicitPath, manifest, err, badZip)) {
            if (badZip) err = "not a zip file: " + explicitPath;
            return false;
        }
        zipPath = explicitPath;
        source = "file";
        return true;
    }
    std::string envzip = envStr("SABYOS_UE4SS_ZIP");
    if (!envzip.empty()) {
        if (!isFile(envzip)) { err = "SABYOS_UE4SS_ZIP not found: " + envzip; return false; }
        bool badZip = false;
        if (!zipManifest(envzip, manifest, err, badZip)) {
            if (badZip) err = "SABYOS_UE4SS_ZIP is not a zip file";
            return false;
        }
        if (manifest.sha256 != ZIP_SHA256) {
            err = "SABYOS_UE4SS_ZIP is not the pinned UE4SS zip";
            return false;
        }
        zipPath = envzip;
        source = "env";
        return true;
    }
    auto caches = cacheZips();
    for (const auto &cache : caches) {
        if (!isFile(cache)) continue;
        bool badZip = false;
        std::string merr;
        Manifest m;
        if (!zipManifest(cache, m, merr, badZip)) continue;
        if (m.sha256 == ZIP_SHA256) {
            zipPath = cache;
            manifest = m;
            source = "cache";
            return true;
        }
    }
    std::string url = envStr("SABYOS_UE4SS_URL");
    if (url.empty()) url = ZIP_URL;
    std::string tmp, cache;
    for (const auto &candidate : caches) {
        std::string part = candidate + ".part-" + std::to_string((long long)::getpid());
        if (!makeDirs(dirName(candidate))) continue;
        int fd = ::open(part.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) continue;
        ::close(fd);
        tmp = part;
        cache = candidate;
        break;
    }
    source = "download";
    if (tmp.empty()) {
        char tmpl[] = "/tmp/sabyos-ue4ss-XXXXXX";
        char *dir = ::mkdtemp(tmpl);
        if (!dir) { err = "no temporary folder"; return false; }
        tmp = joinPath(dir, ZIP_NAME);
        cache.clear();
        source = "download-tmp";
    }
    std::string curl = findTool("curl");
    std::string shortErr = "download failed";
    bool failed = false;
    if (curl.empty()) {
        failed = true;
        shortErr = "curl is not installed";
    } else {
        RunResult r = runCapture({curl, "-fsSL", "--retry", "1", "--connect-timeout", "30",
                                  "--max-time", "180", "-A", "sabyos-lockdown-ue4ss/1.0",
                                  "-o", tmp, url}, 200);
        if (r.rc != 0 || r.timedOut) {
            failed = true;
            std::string e = trim(r.err);
            size_t nlpos = e.find('\n');
            if (nlpos != std::string::npos) e = e.substr(0, nlpos);
            if (!e.empty()) shortErr = e.substr(0, 200);
            else shortErr = r.timedOut ? "timed out" : "download failed";
        }
    }
    if (failed) {
        dropTempZip(tmp);
        err = shortErr;
        return false;
    }
    if (fileSize(tmp) > 64LL * 1024 * 1024) {
        dropTempZip(tmp);
        err = "the download is too large";
        return false;
    }
    std::string hex;
    if (fileSize(tmp) != ZIP_SIZE || !sha256File(tmp, hex) || hex != ZIP_SHA256) {
        dropTempZip(tmp);
        err = "the downloaded file is not the pinned UE4SS zip";
        return false;
    }
    bool badZip = false;
    if (!zipManifest(tmp, manifest, err, badZip)) {
        dropTempZip(tmp);
        if (badZip) err = "the downloaded file is not a zip file";
        return false;
    }
    if (!cache.empty()) {
        ::chmod(tmp.c_str(), 0644);
        if (::rename(tmp.c_str(), cache.c_str()) == 0) {
            manifest.name = ZIP_NAME;
            manifest.path = cache;
            zipPath = cache;
            return true;
        }
        manifest.name = ZIP_NAME;
        manifest.path = tmp;
        zipPath = tmp;
        source = "download";
        return true;
    }
    zipPath = tmp;
    return true;
}

static Marker readMarker(const std::string &win64) {
    Marker m;
    std::string text;
    if (!readFile(joinPath(win64, MARKER_FILE), text)) return m;
    m.exists = true;
    for (const auto &raw : splitLines(text)) {
        size_t eq = raw.find('=');
        if (eq == std::string::npos) continue;
        m.values[trim(raw.substr(0, eq))] = trim(raw.substr(eq + 1));
    }
    return m;
}

static std::string markerText(const Manifest &manifest) {
    std::string version = manifest.sha256 == ZIP_SHA256 ? UE4SS_VERSION : "other";
    std::string dw = manifest.core.count("dwmapi.dll") ? manifest.core.at("dwmapi.dll") : "";
    std::string dd = manifest.core.count("ue4ss/ue4ss.dll") ? manifest.core.at("ue4ss/ue4ss.dll") : "";
    return "sabyOS LOCKDOWN Protocol UE4SS support\n"
           "version=" + version + "\n"
           "zip=" + manifest.name + "\n"
           "zip_sha256=" + manifest.sha256 + "\n"
           "dwmapi_sha256=" + dw + "\n"
           "ue4ss_dll_sha256=" + dd + "\n"
           "lua_fix=" + LUA_FIX_VERSION + "\n"
           "installed=" + nowUtc() + "\n";
}

static bool hasCore(const std::string &win64) {
    return isFile(joinPath(win64, DWMAPI_FILE)) &&
           isFile(joinPath(joinPath(win64, "ue4ss"), "UE4SS.dll")) &&
           isFile(joinPath(joinPath(win64, "ue4ss"), "UE4SS-settings.ini"));
}

static bool coreMatches(const std::string &win64, const std::map<std::string, std::string> &core) {
    std::string sha;
    if (!sha256File(joinPath(win64, DWMAPI_FILE), sha)) return false;
    auto it = core.find("dwmapi.dll");
    if (it == core.end() || sha != it->second) return false;
    if (!sha256File(joinPath(joinPath(win64, "ue4ss"), "UE4SS.dll"), sha)) return false;
    it = core.find("ue4ss/ue4ss.dll");
    if (it == core.end() || sha != it->second) return false;
    return isFile(joinPath(joinPath(win64, "ue4ss"), "UE4SS-settings.ini"));
}

using FixMap = std::map<std::string, std::pair<std::string, std::string>>;

static FixMap luaFixesPinned() {
    FixMap out;
    for (const auto &kv : LUA_FIXES) out[lower(kv.first)] = kv;
    return out;
}

static FixMap luaFixesFor(const Manifest &manifest) {
    std::map<std::string, std::string> wanted;
    for (const auto &kv : LUA_FIXES) wanted[lower(kv.first)] = kv.second;
    FixMap out;
    for (const auto &f : manifest.files) {
        std::string low = lower(f.rel);
        auto it = wanted.find(low);
        if (it != wanted.end() && !out.count(low)) out[low] = {f.rel, it->second};
    }
    return out;
}

static bool luaFixOk(const std::string &win64, const FixMap &fixes) {
    for (const auto &kv : fixes) {
        const std::string &rel = kv.second.first;
        const std::string &data = kv.second.second;
        std::string path = win64;
        size_t start = 0;
        while (start <= rel.size()) {
            size_t slash = rel.find('/', start);
            path = joinPath(path, rel.substr(start, slash == std::string::npos ? std::string::npos : slash - start));
            if (slash == std::string::npos) break;
            start = slash + 1;
        }
        if (isSymlink(path) || !isFile(path)) return false;
        std::string cur;
        if (!readFile(path, cur) || cur != data) return false;
    }
    return true;
}

static bool writeMarker(const std::string &win64, const Manifest &manifest, const Owner &owner) {
    return writeFileAtomic(joinPath(win64, MARKER_FILE), markerText(manifest), owner, 0644, true);
}

static bool upToDate(const std::string &win64, const std::string &sha,
                     const std::map<std::string, std::string> &core, const FixMap &fixes) {
    if (!coreMatches(win64, core)) return false;
    Marker m = readMarker(win64);
    if (!m.exists || m.get("zip_sha256") != sha) return false;
    return luaFixOk(win64, fixes);
}

static bool upToDatePinned(const std::string &win64) {
    return upToDate(win64, ZIP_SHA256, CORE_SHA256, luaFixesPinned());
}

static bool luaOnlyNeeded(const std::string &win64, const std::string &sha,
                          const std::map<std::string, std::string> &core, const FixMap &fixes) {
    if (fixes.empty() || !coreMatches(win64, core)) return false;
    Marker m = readMarker(win64);
    if (!m.exists || m.get("zip_sha256") != sha) return false;
    return !luaFixOk(win64, fixes);
}

static bool isOff(const std::string &win64) {
    return isFile(joinPath(win64, OFF_FILE));
}

static bool otherBuild(const std::string &win64) {
    if (!hasCore(win64)) return false;
    Marker m = readMarker(win64);
    if (m.exists && !m.get("zip_sha256").empty() && m.get("zip_sha256") != ZIP_SHA256) return true;
    // Hotfix 70: UE4SS files from DexLauncher (the newer experimental build)
    // or another installer do not match the pinned sabyOS files. Keep them;
    // installing the old pinned build over them breaks other LOCKDOWN mods.
    return !coreMatches(win64, CORE_SHA256);
}

static bool gameRunning() {
    std::string proc = envStr("SABYOS_PROC");
    if (proc.empty()) proc = "/proc";
    if (!isDir(proc)) return false;
    for (const auto &name : listDir(proc)) {
        bool digits = !name.empty();
        for (char c : name) if (!std::isdigit((unsigned char)c)) { digits = false; break; }
        if (!digits) continue;
        std::string raw;
        if (!readFile(joinPath(joinPath(proc, name), "cmdline"), raw)) continue;
        for (char &c : raw) if (c == '\0') c = ' ';
        if (raw.find("LockdownProtocol-Win64-Shipping.exe") != std::string::npos) return true;
    }
    return false;
}

// Hotfix 70: set dwmapi=native,builtin in every Proton profile when any
// active install has UE4SS files (from sabyOS, DexLauncher or the user).
// Without it, Proton loads its own dwmapi.dll and UE4SS mods never start.
static std::vector<std::string> ensureOverrides(const Collection &coll, bool &anyUe4ss) {
    anyUe4ss = false;
    for (const auto &inst : coll.installs)
        if (!isOff(inst.win64) && hasCore(inst.win64)) anyUe4ss = true;
    std::vector<std::string> changed;
    if (!anyUe4ss) return changed;
    if (gameRunning()) {
        logLine("override: LOCKDOWN Protocol is running; user.reg not changed now");
        return changed;
    }
    for (const auto &prefix : coll.prefixes) {
        std::string action;
        std::map<std::string, std::string> before, after;
        applyPrefixOverride(prefix, action, before, after);
        if (action == "updated") changed.push_back(prefix.user_reg);
    }
    return changed;
}

static std::string joinNames(const std::vector<std::string> &names) {
    std::string out;
    for (size_t k = 0; k < names.size(); ++k) {
        if (k) out += ", ";
        out += names[k];
    }
    return out;
}

static std::vector<std::pair<std::string, std::string>> applyLuaFix(
    const std::string &win64, const Owner &owner, const FixMap &fixes) {
    std::vector<std::pair<std::string, std::string>> actions;
    for (const auto &kv : fixes) {
        const std::string &rel = kv.second.first;
        const std::string &data = kv.second.second;
        std::string dest = win64;
        size_t start = 0;
        while (start <= rel.size()) {
            size_t slash = rel.find('/', start);
            dest += "/" + rel.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
            if (slash == std::string::npos) break;
            start = slash + 1;
        }
        if (isSymlink(dest) || isDir(dest)) {
            actions.push_back({"error", rel});
            continue;
        }
        if (isFile(dest)) {
            std::string cur;
            if (readFile(dest, cur) && cur == data) continue;
            std::string bpath = dest + BACKUP_SUFFIX;
            if (!lexists(bpath)) {
                if (copyFile2(dest, bpath, owner)) actions.push_back({"backup", rel});
            }
        } else {
            if (!makeDirs(dirName(dest), owner)) {
                actions.push_back({"error", rel});
                continue;
            }
        }
        if (!writeFileAtomic(dest, data, owner, 0644, true)) {
            actions.push_back({"error", rel});
            continue;
        }
        actions.push_back({"fixed", rel});
    }
    return actions;
}

static std::vector<std::pair<std::string, std::string>> installOne(
    const Install &inst, const Manifest &manifest, const std::string &zipPath) {
    std::vector<std::pair<std::string, std::string>> actions;
    const std::string &win64 = inst.win64;
    FixMap fixes = luaFixesFor(manifest);
    for (const auto &f : manifest.files) {
        std::string rel = f.rel;
        std::string low = lower(rel);
        std::string data;
        if (fixes.count(low)) {
            data = fixes[low].second;
        } else {
            if (!zipRead(zipPath, f.raw, data)) {
                actions.push_back({"error", rel});
                continue;
            }
        }
        std::string dest = win64;
        size_t start = 0;
        while (start <= rel.size()) {
            size_t slash = rel.find('/', start);
            dest += "/" + rel.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
            if (slash == std::string::npos) break;
            start = slash + 1;
        }
        if (!makeDirs(dirName(dest), inst.owner)) {
            actions.push_back({"error", rel});
            continue;
        }
        if (isSymlink(dest)) {
            if (::unlink(dest.c_str()) != 0) { actions.push_back({"error", rel}); continue; }
        }
        if (isDir(dest)) { actions.push_back({"error", rel}); continue; }
        std::string action = "created";
        if (isFile(dest)) {
            std::string cur;
            bool same = readFile(dest, cur) && cur == data;
            if (same) continue;
            action = "updated";
            std::string bpath = dest + BACKUP_SUFFIX;
            if (!lexists(bpath)) {
                if (copyFile2(dest, bpath, inst.owner)) actions.push_back({"backup", rel});
            }
        }
        if (!writeFileAtomic(dest, data, inst.owner, 0644, true)) {
            actions.push_back({"error", rel});
            continue;
        }
        actions.push_back({action, rel});
    }
    if (writeMarker(win64, manifest, inst.owner)) actions.push_back({"marker", MARKER_FILE});
    else actions.push_back({"error", MARKER_FILE});
    std::string off = joinPath(win64, OFF_FILE);
    if (lexists(off)) {
        if (::unlink(off.c_str()) == 0) actions.push_back({"on", OFF_FILE});
    }
    return actions;
}

static Manifest pinnedManifest() {
    Manifest m;
    m.name = ZIP_NAME;
    m.sha256 = ZIP_SHA256;
    m.core = CORE_SHA256;
    return m;
}

static int countAction(const std::vector<std::pair<std::string, std::string>> &actions,
                       const std::string &name) {
    int n = 0;
    for (const auto &a : actions) if (a.first == name) ++n;
    return n;
}
static bool anyError(const std::vector<std::pair<std::string, std::string>> &actions) {
    for (const auto &a : actions) if (a.first == "error") return true;
    return false;
}

static Json stringsJson(const std::vector<std::string> &v) {
    Json a = Json::array();
    for (const auto &s : v) a.push(Json::str(s));
    return a;
}

static Json statusJson() {
    Collection coll = collect();
    FixMap pinned = luaFixesPinned();
    Json installs = Json::array();
    for (const auto &inst : coll.installs) {
        const std::string &win64 = inst.win64;
        Marker marker = readMarker(win64);
        std::string dsha, usha;
        bool hasDsha = isFile(joinPath(win64, DWMAPI_FILE)) && sha256File(joinPath(win64, DWMAPI_FILE), dsha);
        bool hasUsha = isFile(joinPath(joinPath(win64, "ue4ss"), "UE4SS.dll")) &&
                       sha256File(joinPath(joinPath(win64, "ue4ss"), "UE4SS.dll"), usha);
        std::vector<std::string> mods;
        std::string moddir = joinPath(joinPath(win64, "ue4ss"), "Mods");
        for (const auto &n : listDir(moddir))
            if (isDir(joinPath(moddir, n))) mods.push_back(n);
        Json j = Json::object();
        j.set("win64", Json::str(win64));
        j.set("game", Json::str(inst.game));
        j.set("library", Json::str(inst.library));
        j.set("ue4ss", Json::boolean(hasCore(win64)));
        j.set("pinned", Json::boolean(marker.exists && marker.get("zip_sha256") == ZIP_SHA256));
        j.set("foreign", Json::boolean(otherBuild(win64)));
        j.set("version", marker.exists ? Json::str(marker.get("version")) : Json::null());
        j.set("zip_sha256", marker.exists ? Json::str(marker.get("zip_sha256")) : Json::null());
        j.set("lua_fix", Json::boolean(luaFixOk(win64, pinned)));
        j.set("lua_fix_version", marker.exists ? Json::str(marker.get("lua_fix")) : Json::null());
        j.set("dwmapi_sha256", hasDsha ? Json::str(dsha) : Json::null());
        j.set("ue4ss_dll_sha256", hasUsha ? Json::str(usha) : Json::null());
        j.set("off", Json::boolean(isOff(win64)));
        j.set("mods", stringsJson(mods));
        installs.push(j);
    }
    Json prefixes = Json::array();
    for (const auto &p : coll.prefixes) {
        std::map<std::string, std::string> entries;
        if (p.exists) {
            std::string text;
            if (readFile(p.user_reg, text)) entries = regDwmapiEntries(text);
        }
        Json pj = Json::object();
        pj.set("path", Json::str(p.user_reg));
        pj.set("exists", Json::boolean(p.exists));
        Json dj = Json::object();
        if (p.exists) {
            for (const auto &kv : entries) dj.set(kv.first, Json::str(kv.second));
        }
        pj.set("dwmapi", dj);
        bool overrideOk = false;
        for (const auto &kv : entries) if (lower(kv.second) == OVERRIDE_VALUE) overrideOk = true;
        pj.set("override_ok", Json::boolean(overrideOk));
        pj.set("state", Json::boolean(isFile(p.user_reg + REG_STATE_SUFFIX)));
        prefixes.push(pj);
    }
    std::string cache = rootPath(joinPath(CACHE_DIR, ZIP_NAME));
    std::string userCache = userCacheZip();
    Json cached = Json::object();
    cached.set("path", Json::str(cache));
    cached.set("exists", Json::boolean(isFile(cache)));
    cached.set("user_path", Json::str(userCache));
    cached.set("user_exists", Json::boolean(!userCache.empty() && isFile(userCache)));
    bool installed = false;
    for (const auto &inst : coll.installs)
        if (hasCore(inst.win64)) installed = true;
    Json root = Json::object();
    root.set("ok", Json::boolean(true));
    root.set("game", Json::str(GAME_NAME));
    root.set("appid", Json::str(APPID));
    root.set("ue4ss_version", Json::str(UE4SS_VERSION));
    root.set("zip_url", Json::str(ZIP_URL));
    root.set("zip_sha256", Json::str(ZIP_SHA256));
    root.set("found", Json::boolean(!coll.installs.empty()));
    root.set("installed", Json::boolean(installed));
    root.set("homes", stringsJson(coll.homes));
    root.set("steam_libraries", stringsJson(coll.libraries));
    root.set("installs", installs);
    root.set("prefixes", prefixes);
    root.set("cached_zip", cached);
    root.set("launch_options", Json::str(coll.launchOptions));
    Json ld = Json::array();
    for (const auto &v : launchDwmapiValues(coll.launchOptions)) ld.push(Json::str(v));
    root.set("launch_dwmapi", ld);
    int ldOk = launchDwmapiOk(coll.launchOptions);
    root.set("launch_dwmapi_ok", ldOk < 0 ? Json::null() : Json::boolean(ldOk == 1));
    return root;
}

static int cmdInstall(const std::string &explicitPath) {
    Collection coll = collect();
    auto &installs = coll.installs;
    std::cout << "sabyOS LOCKDOWN Protocol UE4SS support\n";
    std::cout << "---------------------------------------\n";
    if (installs.empty()) {
        std::cout << "LOCKDOWN Protocol was not found in a Steam library yet.\n";
        std::cout << "Install and start the game once, then run this command again.\n";
        return 1;
    }
    std::string zipPath, source, err;
    Manifest manifest;
    if (!ensureZip(explicitPath, zipPath, manifest, source, err)) {
        std::cout << "UE4SS was not installed: " << err << "\n";
        return 1;
    }
    int errors = 0;
    try {
        FixMap fixes = luaFixesFor(manifest);
        for (const auto &inst : installs) {
            const std::string &win64 = inst.win64;
            if (upToDate(win64, manifest.sha256, manifest.core, fixes)) {
                Marker marker = readMarker(win64);
                std::cout << "Game: " << win64 << "\n";
                std::string ver = marker.exists ? marker.get("version") : "";
                if (ver.empty()) ver = "same files";
                std::cout << "  UE4SS is already installed (" << ver << ")\n";
                continue;
            }
            if (luaOnlyNeeded(win64, manifest.sha256, manifest.core, fixes)) {
                auto actions = applyLuaFix(win64, inst.owner, fixes);
                if (!anyError(actions)) {
                    if (!writeMarker(win64, manifest, inst.owner))
                        actions.push_back({"error", MARKER_FILE});
                }
                errors += countAction(actions, "error");
                int fixed = countAction(actions, "fixed");
                int backups = countAction(actions, "backup");
                std::cout << "Game: " << win64 << "\n";
                std::cout << "  patched " << fixed << " UE4SS built-in scripts (server-join fix)\n";
                if (backups) std::cout << "  " << backups << " old files kept as *.sabyos-backup\n";
                continue;
            }
            auto actions = installOne(inst, manifest, zipPath);
            int created = countAction(actions, "created");
            int updated = countAction(actions, "updated");
            int backups = countAction(actions, "backup");
            errors += countAction(actions, "error");
            std::cout << "Game: " << win64 << "\n";
            std::string label = manifest.sha256 == ZIP_SHA256 ? UE4SS_VERSION : manifest.name;
            std::cout << "  installed UE4SS " << label << ": " << created << " new files, "
                      << updated << " replaced\n";
            if (!fixes.empty() && !anyError(actions))
                std::cout << "  patched UE4SS built-in scripts (server-join fix)\n";
            if (backups) std::cout << "  " << backups << " old files kept as *.sabyos-backup\n";
        }
        bool anyPrefix = false;
        for (const auto &prefix : coll.prefixes) {
            std::string action;
            std::map<std::string, std::string> before, after;
            applyPrefixOverride(prefix, action, before, after);
            if (action == "missing") continue;
            anyPrefix = true;
            std::cout << "Proton profile: " << prefix.user_reg << "\n";
            if (action == "updated") {
                std::cout << "  set dwmapi=native,builtin (Proton now loads the"
                             " UE4SS dwmapi.dll)\n";
            } else if (action == "unchanged") {
                std::cout << "  dwmapi=native,builtin is already set\n";
            } else {
                std::cout << "  could not change user.reg\n";
                ++errors;
            }
        }
        if (!anyPrefix) {
            std::cout << "Note: the LOCKDOWN Protocol Proton profile"
                         " (compatdata/2780980) does not exist yet.\n";
            std::cout << "  Start the game once, close it, then run"
                         " sabyos-lockdown-ue4ss again.\n";
            std::cout << "  Or add this Steam Launch Option:"
                         " WINEDLLOVERRIDES=\"dwmapi=n,b\" %command%\n";
        }
        if (launchDwmapiOk(coll.launchOptions) == 0) {
            std::cout << "Note: the Steam Launch Options set dwmapi without the"
                         " builtin fallback.\n";
            std::cout << "  Use WINEDLLOVERRIDES=\"dwmapi=n,b\" %command% or"
                         " remove that part.\n";
        }
        std::cout << "Mods folder: " << joinPath(joinPath(installs[0].win64, "ue4ss"), "Mods") << "\n";
        std::cout << "Close LOCKDOWN Protocol, then start it again.\n";
        return errors ? 1 : 0;
    } catch (...) {
        if (source == "download-tmp") dropTempZip(zipPath);
        std::cout << "UE4SS was not installed\n";
        return 1;
    }
}

static int cmdAuto() {
    if (lockTake() == 2) return 0;
    Collection coll = collect();
    if (coll.installs.empty()) {
        logLine("auto: no LOCKDOWN Protocol Steam install found");
        return 0;
    }
    std::vector<Install> active;
    for (const auto &i : coll.installs) if (!isOff(i.win64)) active.push_back(i);
    if (active.empty()) {
        logLine("auto: every LOCKDOWN Protocol install is marked off (undo)");
        return 0;
    }
    std::vector<Install> todo, others;
    for (const auto &i : active) {
        if (otherBuild(i.win64)) others.push_back(i);
        else todo.push_back(i);
    }
    if (!others.empty()) {
        std::string names;
        for (size_t k = 0; k < others.size(); ++k) {
            if (k) names += ", ";
            names += others[k].win64;
        }
        logLine("auto: other UE4SS build installed; kept it (" + names + ")");
    }
    if (todo.empty()) {
        bool anyUe4ss = false;
        auto changed = ensureOverrides(coll, anyUe4ss);
        if (!changed.empty()) logLine("auto: added dwmapi=native,builtin to " + joinNames(changed));
        return 0;
    }
    std::vector<Install> pending;
    for (const auto &i : todo) {
        if (!upToDatePinned(i.win64)) pending.push_back(i);
    }
    if (!pending.empty()) {
        FixMap pinned = luaFixesPinned();
        std::vector<Install> luaFirst, zipTodo;
        for (const auto &i : pending) {
            if (luaOnlyNeeded(i.win64, ZIP_SHA256, CORE_SHA256, pinned)) luaFirst.push_back(i);
            else zipTodo.push_back(i);
        }
        for (const auto &inst : luaFirst) {
            auto actions = applyLuaFix(inst.win64, inst.owner, pinned);
            if (!anyError(actions)) {
                if (!writeMarker(inst.win64, pinnedManifest(), inst.owner))
                    actions.push_back({"error", MARKER_FILE});
            }
            if (anyError(actions)) {
                logLine("auto: UE4SS script fix in " + inst.win64 + " had errors; will retry");
            } else {
                int fixed = countAction(actions, "fixed");
                logLine("auto: patched " + std::to_string(fixed) + " UE4SS built-in scripts in " +
                        inst.win64 + " (server-join fix)");
            }
        }
        if (!zipTodo.empty()) {
            std::string zipPath, source, err;
            Manifest manifest;
            bool gotZip = ensureZip("", zipPath, manifest, source, err);
            if (!gotZip) {
                logLine("auto: UE4SS download failed (" + err + "); will retry later");
            } else {
                for (const auto &inst : zipTodo) {
                    auto actions = installOne(inst, manifest, zipPath);
                    int created = countAction(actions, "created");
                    int updated = countAction(actions, "updated");
                    if (anyError(actions)) {
                        logLine("auto: UE4SS installed in " + inst.win64 + " with errors");
                    } else {
                        logLine("auto: installed UE4SS " + std::string(UE4SS_VERSION) + " in " +
                                inst.win64 + " (" + std::to_string(created) + " new, " +
                                std::to_string(updated) + " replaced, built-in scripts patched)");
                    }
                }
                if (source == "download-tmp") dropTempZip(zipPath);
                if (source == "download")
                    logLine("auto: downloaded " + std::string(ZIP_NAME) + " to " + zipPath);
            }
        }
    }
    bool anyUe4ss = false;
    auto changed = ensureOverrides(coll, anyUe4ss);
    if (!changed.empty()) logLine("auto: added dwmapi=native,builtin to " + joinNames(changed));
    if (pending.empty() && !todo.empty()) logLine("auto: every LOCKDOWN Protocol install already has UE4SS");
    return 0;
}

static int cmdEnsureOverride() {
    Collection coll = collect();
    bool anyUe4ss = false;
    auto changed = ensureOverrides(coll, anyUe4ss);
    if (!changed.empty()) logLine("override: added dwmapi=native,builtin to " + joinNames(changed));
    return 0;
}

static int cmdUndo() {
    Collection coll = collect();
    if (coll.installs.empty()) {
        std::cout << "sabyOS LOCKDOWN Protocol UE4SS support\n";
        std::cout << "---------------------------------------\n";
        std::cout << "LOCKDOWN Protocol was not found in a Steam library yet.\n";
        return 1;
    }
    std::cout << "sabyOS LOCKDOWN Protocol UE4SS support\n";
    std::cout << "---------------------------------------\n";
    bool changed = false;
    for (const auto &inst : coll.installs) {
        const std::string &win64 = inst.win64;
        std::vector<std::pair<std::string, std::string>> actions;
        std::string marker = joinPath(win64, MARKER_FILE);
        bool ours = isFile(marker);
        for (const auto &rel : UE4SS_FILES) {
            std::string dest = win64;
            size_t start = 0;
            while (start <= rel.size()) {
                size_t slash = rel.find('/', start);
                dest += "/" + rel.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
                if (slash == std::string::npos) break;
                start = slash + 1;
            }
            std::string bpath = dest + BACKUP_SUFFIX;
            if (isFile(bpath)) {
                if (::rename(bpath.c_str(), dest.c_str()) == 0) {
                    chownMaybe(dest, inst.owner);
                    actions.push_back({"restored", rel});
                }
                continue;
            }
            if (ours && (isFile(dest) || isSymlink(dest))) {
                if (::unlink(dest.c_str()) == 0) actions.push_back({"removed", rel});
            }
        }
        if (ours) ::unlink(marker.c_str());
        if (ours) {
            std::set<std::string> dirs;
            for (const auto &rel : UE4SS_FILES) {
                size_t slash = rel.rfind('/');
                if (slash == std::string::npos) continue;
                std::string parent = rel.substr(0, slash);
                std::string cur;
                for (size_t i = 0; i <= parent.size(); ++i) {
                    if (i == parent.size() || parent[i] == '/') {
                        if (!cur.empty()) {
                            dirs.insert(cur);
                            cur += "/";
                        }
                    } else cur += parent[i];
                }
            }
            std::vector<std::string> sorted(dirs.begin(), dirs.end());
            std::sort(sorted.begin(), sorted.end(), [](const std::string &a, const std::string &b) {
                int ca = (int)std::count(a.begin(), a.end(), '/');
                int cb = (int)std::count(b.begin(), b.end(), '/');
                if (ca != cb) return ca > cb;
                return a < b;
            });
            for (const auto &rel : sorted) {
                std::string path = win64;
                size_t start = 0;
                while (start <= rel.size()) {
                    size_t slash2 = rel.find('/', start);
                    path += "/" + rel.substr(start, slash2 == std::string::npos ? std::string::npos : slash2 - start);
                    if (slash2 == std::string::npos) break;
                    start = slash2 + 1;
                }
                ::rmdir(path.c_str());
            }
        }
        writeFileAtomic(joinPath(win64, OFF_FILE),
                        "sabyOS UE4SS support is off for this install\n", inst.owner, 0644, true);
        int removed = countAction(actions, "removed");
        int restored = countAction(actions, "restored");
        std::cout << "Game: " << win64 << "\n";
        if (removed || restored || ours) {
            changed = true;
            std::cout << "  removed " << removed << " files, restored " << restored << " old files\n";
        } else {
            std::cout << "  UE4SS was not installed here (only backups are restored)\n";
        }
        std::cout << "  marked off (the boot check will leave this folder alone)\n";
    }
    for (const auto &prefix : coll.prefixes) {
        std::string action;
        undoPrefixOverride(prefix, action);
        if (action == "restored") {
            changed = true;
            std::cout << "Proton profile: " << prefix.user_reg << "\n";
            std::cout << "  removed the dwmapi=native,builtin setting\n";
        } else if (action == "error") {
            std::cout << "Proton profile: " << prefix.user_reg << "\n";
            std::cout << "  could not change user.reg\n";
        }
    }
    std::cout << "Run sabyos-lockdown-ue4ss to install UE4SS again.\n";
    return changed ? 0 : 1;
}

static const char *HELP =
    "sabyOS LOCKDOWN Protocol UE4SS support (Hotfix 35, 37).\n"
    "\n"
    "Usage:\n"
    "  sabyos-lockdown-ue4ss                Install UE4SS (pinned build)\n"
    "  sabyos-lockdown-ue4ss install [ZIP]  Same; install another UE4SS zip\n"
    "  sabyos-lockdown-ue4ss status         JSON report\n"
    "  sabyos-lockdown-ue4ss undo           Remove UE4SS and the dwmapi override\n"
    "  sabyos-lockdown-ue4ss --auto         Boot/update mode: install when\n"
    "                                       missing; quiet; writes a log\n"
    "  sabyos-lockdown-ue4ss --ensure-override\n"
    "                                       Set dwmapi=native,builtin when\n"
    "                                       UE4SS files exist (fast, no download)\n"
    "  sabyos-lockdown-ue4ss help           Show this text\n"
    "Close LOCKDOWN Protocol before you run it.\n"
    "Hotfix 70: an existing UE4SS from DexLauncher or the user is kept, and\n"
    "the Proton dwmapi override is applied for it too.\n";

int main(int argc, char **argv) {
    PREFIX = rootStrip(envStr("SABYOS_ROOT"));
    std::string mode = "install";
    std::string explicitPath;
    bool autoMode = false;
    bool overrideMode = false;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--auto" || arg == "auto") {
            autoMode = true;
        } else if (arg == "--ensure-override" || arg == "ensure-override") {
            overrideMode = true;
        } else if (arg == "status") {
            mode = "status";
        } else if (arg == "undo") {
            mode = "undo";
        } else if (arg == "install" || arg == "apply" || arg == "fix") {
            mode = "install";
        } else if (arg == "help" || arg == "-h" || arg == "--help") {
            std::cout << HELP;
            return 0;
        } else if (!arg.empty() && arg[0] == '-') {
            std::cout << "Usage: sabyos-lockdown-ue4ss"
                         " [install [ZIP] | status | undo | --auto]\n";
            return 2;
        } else if (explicitPath.empty()) {
            explicitPath = arg;
        } else {
            std::cout << "Usage: sabyos-lockdown-ue4ss"
                         " [install [ZIP] | status | undo | --auto]\n";
            return 2;
        }
    }
    if (mode == "status") {
        std::cout << jsonDump(statusJson()) << "\n";
        return 0;
    }
    if (autoMode) return cmdAuto();
    if (overrideMode) return cmdEnsureOverride();
    if (mode == "undo") return cmdUndo();
    return cmdInstall(explicitPath);
}
