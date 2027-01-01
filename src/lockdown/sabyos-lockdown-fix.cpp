// sabyOS LOCKDOWN Protocol renderer fix - C++17, no Python.
// Keeps Engine.ini renderer (Vulkan) + low-memory settings and cleans Steam
// Launch Options, like the original helper (Hotfix 34, 59, 62).
#include "common.h"

using namespace saby;

static const char *APPID = "2780980";
static const char *GAME_NAME = "LOCKDOWN Protocol";
static const char *SECTION = "/Script/WindowsTargetPlatform.WindowsTargetSettings";
static const char *RHI_OPTION = "DefaultGraphicsRHI";
static const char *RHI_VULKAN = "DefaultGraphicsRHI_Vulkan";
static const char *RHI_DX12 = "DefaultGraphicsRHI_DX12";
static const char *RHI_DX11 = "DefaultGraphicsRHI_DX11";
static const char *BACKUP_SUFFIX = ".sabyos-backup";
static const char *OFF_SUFFIX = ".sabyos-off";
static const char *LOG_PATH = "/var/log/sabyos-lockdown-fix.log";
static const char *GPU_CONF = "/etc/sabyos/gpu-driver.conf";
static const char *LOW_MEM_SECTION = "SystemSettings";
static const char *LOW_MEM_MARKER = "; sabyOS low-memory settings (Hotfix 62)";

static const std::vector<std::pair<std::string, std::string>> LOW_MEM_KEYS = {
    {"r.Streaming.PoolSize", "512"},
    {"r.Streaming.MaxTempMemoryAllowed", "32"},
    {"r.Streaming.HLODStrategy", "0"},
    {"r.Shadow.Virtual.Enable", "0"},
    {"r.Shadow.MaxResolution", "1024"},
    {"r.Shadow.MaxCSMResolution", "1024"},
    {"r.Shadow.CSM.MaxCascades", "2"},
    {"r.Shadow.DistanceScale", "0.7"},
    {"r.DynamicGlobalIlluminationMethod", "0"},
    {"r.ReflectionMethod", "0"},
    {"r.Lumen.HardwareRayTracing", "0"},
    {"r.ScreenPercentage", "67"},
    {"r.AntiAliasingMethod", "1"},
    {"r.VolumetricFog", "0"},
    {"r.SSR.Quality", "0"},
    {"r.MotionBlurQuality", "0"},
    {"r.BloomQuality", "0"},
    {"r.DepthOfFieldQuality", "0"},
    {"r.SceneColorFringeQuality", "0"},
    {"r.LensFlareQuality", "0"},
    {"t.MaxFPS", "60"},
};

static std::string PREFIX;

static std::string rootPath(const std::string &path) { return PREFIX + path; }

static void logLine(const std::string &text) {
    std::string path = rootPath(LOG_PATH);
    makeDirs(dirName(path));
    std::ofstream out(path, std::ios::binary | std::ios::app);
    if (out) out << nowLocal() << " " << text << "\n";
}

static std::string gpuMode() {
    std::string text;
    if (!readFile(rootPath(GPU_CONF), text)) return "stable";
    for (auto &raw : splitLines(text)) {
        std::string line = trim(raw);
        if (startsWith(line, "SABYOS_GPU_DRIVER=")) {
            std::string value = line.substr(line.find('=') + 1);
            value = trim(value);
            while (!value.empty() && (value.front() == '"' || value.front() == '\'')) value.erase(value.begin());
            while (!value.empty() && (value.back() == '"' || value.back() == '\'')) value.pop_back();
            value = lower(value);
            if (value == "new" || value == "backports" || value == "25" || value == "25.0") return "new";
            return "stable";
        }
    }
    return "stable";
}

static bool currentRhi(const std::string &text, std::string &value) {
    std::string section;
    bool found = false;
    for (const auto &raw : splitLines(text)) {
        std::string s = trim(raw);
        if (s.size() >= 2 && s.front() == '[' && s.back() == ']') {
            section = trim(s.substr(1, s.size() - 2));
            continue;
        }
        if (section != SECTION || startsWith(s, ";") || startsWith(s, "#")) continue;
        size_t eq = s.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(s.substr(0, eq));
        if (lower(key) == lower(RHI_OPTION)) {
            value = trim(s.substr(eq + 1));
            found = true;
        }
    }
    return found;
}

static std::string setRhiText(const std::string &text, const std::string &value) {
    std::string nl = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    std::vector<std::string> out;
    std::string section;
    bool keyDone = false, seen = false;
    for (const auto &raw : splitLines(text)) {
        std::string s = trim(raw);
        if (s.size() >= 2 && s.front() == '[' && s.back() == ']') {
            if (section == SECTION && !keyDone) {
                out.push_back(std::string(RHI_OPTION) + "=" + value);
                keyDone = true;
            }
            section = trim(s.substr(1, s.size() - 2));
            if (section == SECTION) seen = true;
            out.push_back(raw);
            continue;
        }
        if (section == SECTION && !startsWith(s, ";") && !startsWith(s, "#")) {
            size_t eq = s.find('=');
            if (eq != std::string::npos &&
                lower(trim(s.substr(0, eq))) == lower(RHI_OPTION)) {
                if (!keyDone) {
                    out.push_back(std::string(RHI_OPTION) + "=" + value);
                    keyDone = true;
                }
                continue;
            }
        }
        out.push_back(raw);
    }
    if (seen) {
        if (!keyDone) out.push_back(std::string(RHI_OPTION) + "=" + value);
        return joinLines(out, nl) + nl;
    }
    std::string body = joinLines(out, nl);
    if (!body.empty()) {
        if (!endsWith(body, nl)) body += nl;
        if (!endsWith(body, nl + nl)) body += nl;
    }
    return body + "[" + SECTION + "]" + nl + RHI_OPTION + "=" + value + nl;
}

static std::string removeRhiText(const std::string &text) {
    std::string nl = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    std::vector<std::pair<bool, std::string>> keep;
    std::string section;
    bool changed = false;
    for (const auto &raw : splitLines(text)) {
        std::string s = trim(raw);
        if (s.size() >= 2 && s.front() == '[' && s.back() == ']') {
            section = trim(s.substr(1, s.size() - 2));
            keep.push_back({true, raw});
            continue;
        }
        if (section == SECTION && !startsWith(s, ";") && !startsWith(s, "#")) {
            size_t eq = s.find('=');
            if (eq != std::string::npos &&
                lower(trim(s.substr(0, eq))) == lower(RHI_OPTION)) {
                keep.push_back({false, raw});
                changed = true;
                continue;
            }
        }
        keep.push_back({true, raw});
    }
    if (!changed) return text;
    std::vector<std::string> result;
    size_t i = 0;
    while (i < keep.size()) {
        bool ok = keep[i].first;
        const std::string raw = keep[i].second;
        std::string s = trim(raw);
        bool isHeader = ok && s.size() >= 2 && s.front() == '[' && s.back() == ']';
        if (isHeader && trim(s.substr(1, s.size() - 2)) == SECTION) {
            size_t j = i + 1;
            bool content = false;
            while (j < keep.size()) {
                bool ok2 = keep[j].first;
                std::string s2 = trim(keep[j].second);
                if (ok2 && s2.size() >= 2 && s2.front() == '[' && s2.back() == ']') break;
                if (ok2 && !s2.empty()) content = true;
                ++j;
            }
            if (!content) {
                ++i;
                while (i < keep.size()) {
                    bool ok2 = keep[i].first;
                    std::string s2 = trim(keep[i].second);
                    if (ok2 && s2.size() >= 2 && s2.front() == '[' && s2.back() == ']') break;
                    if (ok2 && s2.empty()) result.push_back(keep[i].second);
                    ++i;
                }
                continue;
            }
        }
        if (ok) result.push_back(raw);
        ++i;
    }
    if (result.empty()) return "";
    return joinLines(result, nl) + nl;
}

static std::string stripLowMemoryText(const std::string &text) {
    std::string nl = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    auto lines = splitLines(text);
    std::vector<std::string> out;
    size_t i = 0;
    while (i < lines.size()) {
        if (trim(lines[i]) == LOW_MEM_MARKER) {
            ++i;
            if (i < lines.size() && trim(lines[i]) == std::string("[") + LOW_MEM_SECTION + "]") {
                ++i;
                while (i < lines.size()) {
                    std::string s = trim(lines[i]);
                    if (s.size() >= 2 && s.front() == '[' && s.back() == ']') break;
                    ++i;
                }
            }
            continue;
        }
        out.push_back(lines[i]);
        ++i;
    }
    std::string res = joinLines(out, nl);
    if (!res.empty()) res = rstripCRLF(res) + nl;
    return res;
}

static std::string setLowMemoryText(const std::string &text) {
    std::string nl = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    std::string base = rstripCRLF(stripLowMemoryText(text));
    std::vector<std::string> blockLines{LOW_MEM_MARKER, std::string("[") + LOW_MEM_SECTION + "]"};
    for (const auto &kv : LOW_MEM_KEYS) blockLines.push_back(kv.first + "=" + kv.second);
    std::string block = joinLines(blockLines, nl) + nl;
    if (base.empty()) return block;
    return base + nl + nl + block;
}

struct Target {
    std::string path;
    bool exists = false;
    Owner owner;
    std::string kind = "saved";
};

struct Collection {
    std::vector<std::string> homes;
    std::vector<std::string> libraries;
    bool installed = false;
    std::vector<Target> targets;
};

static std::vector<std::string> lockdownDirs(const std::string &parent) {
    std::vector<std::string> out;
    for (const auto &name : listDir(parent)) {
        std::string low = lower(name);
        if (contains(low, "lockdown") && contains(low, "protocol")) {
            std::string path = joinPath(parent, name);
            if (isDir(path)) out.push_back(path);
        }
    }
    return out;
}

static bool gameInstalled(const std::string &library) {
    std::string common = joinPath(library, "common");
    for (const auto &name : listDir(common)) {
        std::string low = lower(trim(name));
        if (contains(low, "lockdown") && contains(low, "protocol")) {
            if (isDir(joinPath(common, name))) return true;
        }
    }
    return false;
}

static Collection collectTargets() {
    Collection coll;
    coll.homes = homeDirs(PREFIX);
    std::map<std::string, size_t> index;
    auto add = [&](const std::string &path, bool exists, const Owner &owner,
                   const std::string &kind = "saved") {
        std::string norm = normalizePath(path);
        auto it = index.find(norm);
        if (it != index.end()) {
            if (exists) coll.targets[it->second].exists = true;
            return;
        }
        Target t;
        t.path = norm;
        t.exists = exists;
        t.owner = owner;
        t.kind = kind;
        index[norm] = coll.targets.size();
        coll.targets.push_back(t);
    };

    auto addUserTargets = [&](const std::string &userDir, const Owner &owner, bool createMissing) {
        std::string local = joinPath(joinPath(userDir, "AppData"), "Local");
        auto projects = lockdownDirs(local);
        if (projects.empty() && createMissing) {
            projects = {joinPath(local, "LockdownProtocol"), joinPath(local, "UE-LockdownProtocol")};
        }
        for (const auto &proj : projects) {
            std::string config = joinPath(joinPath(proj, "Saved"), "Config");
            std::vector<std::string> found;
            for (const auto &sub : listDir(config)) {
                std::string candidate = joinPath(joinPath(config, sub), "Engine.ini");
                if (isFile(candidate)) found.push_back(candidate);
            }
            if (!found.empty()) {
                for (const auto &path : found) add(path, true, owner);
                continue;
            }
            std::vector<std::string> subdirs;
            for (const auto &name : listDir(config)) {
                if (isDir(joinPath(config, name))) subdirs.push_back(name);
            }
            if (subdirs.empty()) subdirs.push_back("Windows");
            for (const auto &name : subdirs)
                add(joinPath(joinPath(config, name), "Engine.ini"), false, owner);
        }
    };

    auto addDefaultTargets = [&](const std::string &gameDir, const Owner &owner) {
        std::string direct = joinPath(joinPath(gameDir, "Config"), "DefaultEngine.ini");
        if (isFile(direct)) add(direct, true, owner, "default");
        for (const auto &name : listDir(gameDir)) {
            std::string sub = joinPath(gameDir, name);
            if (!isDir(sub)) continue;
            std::string path = joinPath(joinPath(sub, "Config"), "DefaultEngine.ini");
            if (isFile(path)) add(path, true, owner, "default");
        }
    };

    for (const auto &home : coll.homes) {
        Owner owner = ownerOf(home);
        for (const auto &library : steamLibraries(home)) {
            if (std::find(coll.libraries.begin(), coll.libraries.end(), library) == coll.libraries.end())
                coll.libraries.push_back(library);
            bool game = gameInstalled(library);
            coll.installed = coll.installed || game;
            std::string pfx = joinPath(joinPath(joinPath(library, "compatdata"), APPID), "pfx");
            std::string users = joinPath(joinPath(pfx, "drive_c"), "users");
            size_t before = coll.targets.size();
            for (const auto &userName : listDir(users)) {
                std::string userDir = joinPath(users, userName);
                if (isDir(userDir)) addUserTargets(userDir, owner, false);
            }
            std::string compat = joinPath(joinPath(library, "compatdata"), APPID);
            if (coll.targets.size() == before && (isDir(compat) || game)) {
                std::vector<std::string> candidates;
                for (const auto &name : listDir(users)) {
                    if (isDir(joinPath(users, name))) candidates.push_back(name);
                }
                std::string user;
                if (std::find(candidates.begin(), candidates.end(), "steamuser") != candidates.end())
                    user = "steamuser";
                else if (!candidates.empty())
                    user = candidates.front();
                if (!user.empty()) addUserTargets(joinPath(users, user), owner, true);
            }
            for (const auto &gameDir : lockdownDirs(joinPath(library, "common")))
                addDefaultTargets(gameDir, owner);
        }
        for (const auto &name : listDir(home)) {
            if (!startsWith(name, ".wine")) continue;
            std::string prefix = joinPath(home, name);
            std::string users = joinPath(joinPath(prefix, "drive_c"), "users");
            if (!isDir(users)) continue;
            for (const auto &userName : listDir(users)) {
                std::string userDir = joinPath(users, userName);
                if (isDir(userDir)) addUserTargets(userDir, owner, false);
            }
        }
    }
    return coll;
}

// --- Steam Launch Options ------------------------------------------------
static bool isLaunchFlagBoundaryBefore(const std::string &v, size_t pos) {
    return pos == 0 || std::isspace((unsigned char)v[pos - 1]);
}
static bool isLaunchFlagBoundaryAfter(const std::string &v, size_t end) {
    return end >= v.size() || std::isspace((unsigned char)v[end]);
}
static const std::vector<std::string> &launchFlags() {
    static const std::vector<std::string> flags = {
        "-dx11", "-d3d11", "-dx12", "-d3d12", "-vulkan-1", "-vulkan",
        "LP_DX11=1", "LP_DX12=1"};
    return flags;
}
static std::vector<std::string> findLaunchFlags(const std::string &value) {
    std::vector<std::string> out;
    for (size_t i = 0; i < value.size(); ++i) {
        if (!isLaunchFlagBoundaryBefore(value, i)) continue;
        for (const auto &flag : launchFlags()) {
            size_t len = flag.size();
            if (i + len > value.size()) continue;
            if (lower(value.substr(i, len)) != lower(flag)) continue;
            if (!isLaunchFlagBoundaryAfter(value, i + len)) continue;
            out.push_back(value.substr(i, len));
            i += len - 1;
            break;
        }
    }
    return out;
}

static std::string removeLaunchFlags(const std::string &value) {
    std::string out;
    for (size_t i = 0; i < value.size(); ++i) {
        if (isLaunchFlagBoundaryBefore(value, i)) {
            bool matched = false;
            for (const auto &flag : launchFlags()) {
                size_t len = flag.size();
                if (i + len > value.size()) continue;
                if (lower(value.substr(i, len)) != lower(flag)) continue;
                if (!isLaunchFlagBoundaryAfter(value, i + len)) continue;
                i += len - 1;
                matched = true;
                break;
            }
            if (matched) continue;
        }
        out += value[i];
    }
    // collapse two or more spaces/tabs to one space, then strip
    std::string collapsed;
    bool inSpace = false;
    for (char c : out) {
        if (c == ' ' || c == '\t') {
            if (!inSpace) collapsed += ' ';
            inSpace = true;
        } else {
            collapsed += c;
            inSpace = false;
        }
    }
    return trim(collapsed);
}

static std::string unescapeVdf(const std::string &raw) {
    std::string out;
    for (size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 1 < raw.size() &&
            (raw[i + 1] == '"' || raw[i + 1] == '\\')) {
            out += raw[i + 1];
            ++i;
        } else {
            out += raw[i];
        }
    }
    return out;
}

static std::string escapeVdf(const std::string &value) {
    std::string out;
    for (char c : value) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else out += c;
    }
    return out;
}

struct VdfTokenSpan {
    bool isString;
    std::string value;   // unescaped for strings
    std::string raw;     // raw content inside quotes for strings
    size_t start = 0, end = 0; // raw content positions
};

static std::vector<VdfTokenSpan> vdfTokenSpans(const std::string &text) {
    std::vector<VdfTokenSpan> tokens;
    size_t i = 0, n = text.size();
    while (i < n) {
        char c = text[i];
        if (c == '{' || c == '}') {
            VdfTokenSpan t;
            t.isString = false;
            t.value = std::string(1, c);
            t.start = t.end = i;
            tokens.push_back(t);
            ++i;
        } else if (c == '"') {
            size_t s = i + 1, j = s;
            while (j < n && text[j] != '"') {
                if (text[j] == '\\' && j + 1 < n) j += 2;
                else ++j;
            }
            VdfTokenSpan t;
            t.isString = true;
            t.raw = text.substr(s, j - s);
            t.start = s;
            t.end = j;
            // Python's regex unescape only \\(["\\])
            t.value = unescapeVdf(t.raw);
            tokens.push_back(t);
            i = j < n ? j + 1 : n;
        } else {
            ++i;
        }
    }
    return tokens;
}

static bool vdfValueSpan(const std::string &text, const std::string &appid,
                         const std::string &wanted, size_t &start, size_t &end,
                         std::string &raw) {
    auto tokens = vdfTokenSpans(text);
    std::vector<std::string> stack;
    size_t i = 0;
    while (i < tokens.size()) {
        const auto &tok = tokens[i];
        if (tok.isString) {
            if (i + 1 < tokens.size() && !tokens[i + 1].isString && tokens[i + 1].value == "{") {
                stack.push_back(tok.value);
                i += 2;
                continue;
            }
            if (std::find(stack.begin(), stack.end(), appid) != stack.end() &&
                i + 1 < tokens.size() && tokens[i + 1].isString) {
                if (tok.value == wanted) {
                    start = tokens[i + 1].start;
                    end = tokens[i + 1].end;
                    raw = tokens[i + 1].raw;
                    return true;
                }
                i += 2;
                continue;
            }
            ++i;
            continue;
        }
        if (tok.value == "}" && !stack.empty()) stack.pop_back();
        ++i;
    }
    return false;
}

static std::vector<std::string> launchConfigFiles(const std::vector<std::string> &homes) {
    std::vector<std::string> paths;
    std::set<std::string> seen;
    for (const auto &home : homes) {
        for (const auto &rel : steamRels()) {
            std::string userdata = joinPath(joinPath(home, rel), "userdata");
            if (!isDir(userdata)) continue;
            for (const auto &name : listDir(userdata)) {
                std::string vdf = joinPath(userdata, name + "/config/localconfig.vdf");
                if (!isFile(vdf)) continue;
                std::string real = realPathOf(vdf);
                if (seen.count(real)) continue;
                seen.insert(real);
                paths.push_back(vdf);
            }
        }
    }
    return paths;
}

struct LaunchFix {
    std::string path, before, after;
    std::vector<std::string> removed;
};

static std::vector<LaunchFix> fixLaunchOptions(const Collection &coll, bool autoMode) {
    if (autoMode) {
        if (coll.targets.empty()) return {};
        bool managed = false;
        for (const auto &t : coll.targets) {
            if (!isFile(t.path + OFF_SUFFIX)) { managed = true; break; }
        }
        if (!managed) return {};
    }
    std::vector<LaunchFix> results;
    for (const auto &vdf : launchConfigFiles(coll.homes)) {
        size_t start = 0, end = 0;
        std::string raw, text;
        if (!readFile(vdf, text)) continue;
        if (!vdfValueSpan(text, APPID, "LaunchOptions", start, end, raw)) continue;
        std::string value = unescapeVdf(raw);
        auto flags = findLaunchFlags(value);
        if (flags.empty()) continue;
        std::string newValue = removeLaunchFlags(value);
        std::string newText = text.substr(0, start) + escapeVdf(newValue) + text.substr(end);
        Owner owner = ownerOf(vdf);
        int mode = fileMode(vdf);
        if (!writeFileAtomic(vdf, newText, owner, mode, true)) continue;
        LaunchFix f;
        f.path = vdf;
        f.before = value;
        f.after = newValue;
        f.removed = flags;
        results.push_back(f);
    }
    return results;
}

// --- status / apply / undo ----------------------------------------------
struct ApplyResult {
    std::string path, action;
    bool hasBefore = false;
    std::string before, after;
};

static Json targetConfigJson(const Target &t) {
    Json j = Json::object();
    j.set("path", Json::str(t.path));
    j.set("kind", Json::str(t.kind.empty() ? "saved" : t.kind));
    bool exists = isFile(t.path);
    j.set("exists", Json::boolean(exists));
    std::string rhi;
    bool lowMemory = false;
    bool hasRhi = false;
    if (exists) {
        std::string text;
        if (readFile(t.path, text)) {
            hasRhi = currentRhi(text, rhi);
            lowMemory = text.find(LOW_MEM_MARKER) != std::string::npos;
        }
    }
    j.set("rhi", hasRhi ? Json::str(rhi) : Json::null());
    j.set("low_memory", Json::boolean(lowMemory));
    j.set("backup", Json::boolean(isFile(t.path + BACKUP_SUFFIX)));
    j.set("auto_off", Json::boolean(isFile(t.path + OFF_SUFFIX)));
    return j;
}

static Json statusJson() {
    Collection coll = collectTargets();
    Json root = Json::object();
    root.set("ok", Json::boolean(true));
    root.set("game", Json::str(GAME_NAME));
    root.set("appid", Json::str(APPID));
    root.set("target_rhi", Json::str(RHI_VULKAN));
    root.set("gpu_mode", Json::str(gpuMode()));
    root.set("found", Json::boolean(!coll.targets.empty()));
    root.set("installed", Json::boolean(coll.installed));
    Json homes = Json::array();
    for (const auto &h : coll.homes) homes.push(Json::str(h));
    root.set("homes", homes);
    Json libs = Json::array();
    for (const auto &l : coll.libraries) libs.push(Json::str(l));
    root.set("steam_libraries", libs);
    Json configs = Json::array();
    for (const auto &t : coll.targets) configs.push(targetConfigJson(t));
    root.set("configs", configs);
    std::string launch = steamLaunchOptions(coll.homes, APPID);
    root.set("launch_options", Json::str(launch));
    Json flags = Json::array();
    for (const auto &f : findLaunchFlags(launch)) flags.push(Json::str(f));
    root.set("launch_option_flags", flags);
    return root;
}

static void clearOff(const Collection &coll) {
    for (const auto &t : coll.targets) ::unlink((t.path + OFF_SUFFIX).c_str());
}

static Collection applyValue(const std::string &value, bool autoMode,
                             std::vector<ApplyResult> &results) {
    Collection coll = collectTargets();
    auto noEmptyBefore = [&]() {
        // Hotfix 59/62 behavior: --auto always writes the native Vulkan
        // renderer; DirectX 12 is not kept any more.
    };
    (void)noEmptyBefore;
    for (const auto &t : coll.targets) {
        const std::string &path = t.path;
        if (t.kind == "default" && !isFile(path)) continue;
        if (autoMode && isFile(path + OFF_SUFFIX)) continue;
        if (!isFile(path)) {
            std::string initial = std::string("[") + SECTION + "]\n" + RHI_OPTION + "=" + value + "\n";
            std::string text = setLowMemoryText(initial);
            if (!writeFileAtomic(path, text, t.owner, 0644, true)) continue;
            ApplyResult r;
            r.path = path;
            r.action = "created";
            r.hasBefore = false;
            r.after = value;
            results.push_back(r);
            continue;
        }
        std::string old;
        if (!readFile(path, old)) continue;
        std::string before;
        bool hasBefore = currentRhi(old, before);
        std::string newText = setRhiText(old, value);
        newText = setLowMemoryText(newText);
        std::string after;
        bool hasAfter = currentRhi(newText, after);
        if (!hasAfter) after = value;
        if (newText == old && after == value) {
            ApplyResult r;
            r.path = path;
            r.action = autoMode && before == RHI_VULKAN ? "kept" : "unchanged";
            r.hasBefore = hasBefore;
            r.before = before;
            r.after = after;
            results.push_back(r);
            continue;
        }
        std::string bpath = path + BACKUP_SUFFIX;
        if (!isFile(bpath)) {
            if (!copyFile2(path, bpath)) { /* best effort */ }
        }
        Owner owner = ownerOf(path);
        int mode = fileMode(path);
        if (!writeFileAtomic(path, newText, owner, mode, true)) continue;
        ApplyResult r;
        r.path = path;
        r.action = "updated";
        r.hasBefore = hasBefore;
        r.before = before;
        r.after = after;
        results.push_back(r);
    }
    return coll;
}

struct UndoResult {
    std::string path, action;
    bool hasRhi = false;
    std::string rhi;
};

static Collection undoChanges(std::vector<UndoResult> &results) {
    Collection coll = collectTargets();
    for (const auto &t : coll.targets) {
        const std::string &path = t.path;
        std::string bpath = path + BACKUP_SUFFIX;
        if (isFile(bpath)) {
            std::string old;
            if (!readFile(bpath, old)) continue;
            Owner owner = pathExists(path) ? ownerOf(path) : ownerOf(bpath);
            int mode = pathExists(path) ? fileMode(path) : fileMode(bpath);
            if (!writeFileAtomic(path, old, owner, mode, true)) continue;
            ::unlink(bpath.c_str());
            {
                std::ofstream off(path + OFF_SUFFIX, std::ios::binary | std::ios::trunc);
                if (off) off << "sabyOS renderer fix is off for this profile\n";
            }
            UndoResult r;
            r.path = path;
            r.action = "restored";
            r.hasRhi = currentRhi(old, r.rhi);
            results.push_back(r);
            continue;
        }
        if (isFile(path)) {
            std::string text;
            if (!readFile(path, text)) continue;
            std::string newText = removeRhiText(stripLowMemoryText(text));
            Owner owner = ownerOf(path);
            int mode = fileMode(path);
            UndoResult r;
            r.path = path;
            if (newText != text) {
                if (!writeFileAtomic(path, newText, owner, mode, true)) continue;
                r.action = "removed";
                r.hasRhi = currentRhi(newText, r.rhi);
            } else {
                r.action = "unchanged";
                r.hasRhi = currentRhi(text, r.rhi);
            }
            {
                std::ofstream off(path + OFF_SUFFIX, std::ios::binary | std::ios::trunc);
                if (!off) continue;
                off << "sabyOS renderer fix is off for this profile\n";
            }
            results.push_back(r);
        }
    }
    return coll;
}

static const char *HELP =
    "sabyOS LOCKDOWN Protocol renderer fix (Hotfix 34).\n"
    "\n"
    "Usage:\n"
    "  sabyos-lockdown-fix            Set the Vulkan renderer (default)\n"
    "  sabyos-lockdown-fix dx12       Try DirectX 12 (vkd3d-proton) instead\n"
    "  sabyos-lockdown-fix dx11       Back to DirectX 11 (the old, crashing mode)\n"
    "  sabyos-lockdown-fix undo       Restore the backup and stay off at boot\n"
    "  sabyos-lockdown-fix status     JSON report\n"
    "  sabyos-lockdown-fix --auto     Boot/update/watch mode: always set Vulkan\n"
    "                                 in every LOCKDOWN Protocol Engine.ini\n"
    "                                 and remove renderer flags from the Steam\n"
    "                                 Launch Options.\n"
    "Close LOCKDOWN Protocol before you change the renderer.\n";

int main(int argc, char **argv) {
    PREFIX = rootStrip(envStr("SABYOS_ROOT"));
    std::string mode = "apply";
    std::string value = RHI_VULKAN;
    bool autoMode = false;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--auto" || arg == "auto") {
            autoMode = true;
            mode = "apply";
        } else if (arg == "status") {
            mode = "status";
        } else if (arg == "undo") {
            mode = "undo";
        } else if (arg == "apply" || arg == "fix" || arg == "vulkan" || arg == "--vulkan") {
            value = RHI_VULKAN;
        } else if (arg == "dx12" || arg == "d3d12" || arg == "--dx12") {
            value = RHI_DX12;
        } else if (arg == "dx11" || arg == "d3d11" || arg == "--dx11") {
            value = RHI_DX11;
        } else if (arg == "help" || arg == "-h" || arg == "--help") {
            std::cout << HELP;
            return 0;
        } else {
            std::cout << "Usage: sabyos-lockdown-fix [status|undo|dx11|dx12|vulkan|--auto]\n";
            return 2;
        }
    }
    if (mode == "status") {
        std::cout << jsonDump(statusJson()) << "\n";
        return 0;
    }
    if (autoMode) {
        std::vector<ApplyResult> results;
        Collection coll = applyValue(RHI_VULKAN, true, results);
        auto launchFixes = fixLaunchOptions(coll, true);
        std::vector<const ApplyResult *> changed;
        for (const auto &r : results)
            if (r.action == "created" || r.action == "updated") changed.push_back(&r);
        if (!changed.empty() || !launchFixes.empty()) {
            std::string parts;
            if (!changed.empty()) {
                std::string s;
                for (size_t i = 0; i < changed.size(); ++i) {
                    if (i) s += ", ";
                    s += changed[i]->action + " (" + changed[i]->path + ")";
                }
                parts += s;
            }
            if (!launchFixes.empty()) {
                if (!parts.empty()) parts += "; ";
                std::string s;
                for (size_t i = 0; i < launchFixes.size(); ++i) {
                    if (i) s += "; ";
                    std::string flags;
                    for (size_t f = 0; f < launchFixes[i].removed.size(); ++f) {
                        if (f) flags += " ";
                        flags += launchFixes[i].removed[f];
                    }
                    s += "launch options: removed " + flags + " (" + launchFixes[i].path + ")";
                }
                parts += s;
            }
            logLine("auto (gpu mode " + gpuMode() + "): " + parts);
        }
        return 0;
    }
    if (mode == "undo") {
        std::vector<UndoResult> results;
        undoChanges(results);
        std::cout << "sabyOS LOCKDOWN Protocol renderer fix\n";
        std::cout << "--------------------------------------\n";
        if (results.empty()) {
            std::cout << "No LOCKDOWN Protocol Engine.ini was found.\n";
            return 1;
        }
        for (const auto &r : results) {
            std::cout << "File: " << r.path << "\n";
            if (r.action == "restored") {
                std::cout << "  restored the backup (renderer: "
                          << (r.hasRhi ? r.rhi : "not set") << ")\n";
            } else if (r.action == "removed") {
                std::cout << "  removed the renderer setting\n";
            } else {
                std::cout << "  nothing to change\n";
            }
        }
        std::cout << "The boot check will leave this profile alone until you run\n";
        std::cout << "sabyos-lockdown-fix again or update sabyOS.\n";
        return 0;
    }
    std::vector<ApplyResult> results;
    Collection coll = applyValue(value, false, results);
    clearOff(coll);
    coll = collectTargets();
    auto launchFixes = fixLaunchOptions(coll, false);
    std::cout << "sabyOS LOCKDOWN Protocol renderer fix\n";
    std::cout << "--------------------------------------\n";
    if (results.empty()) {
        std::cout << "LOCKDOWN Protocol was not found in a Steam library or a\n";
        std::cout << "Proton/Wine profile yet. Start the game once, close it, then\n";
        std::cout << "run sabyos-lockdown-fix again.\n";
        return 1;
    }
    bool changed = false;
    for (const auto &r : results) {
        std::cout << "File: " << r.path << "\n";
        std::string before = r.hasBefore && !r.before.empty() ? r.before : "not set";
        if (r.action == "created") {
            std::cout << "  created: " << before << " -> " << r.after << "\n";
            changed = true;
        } else if (r.action == "updated") {
            std::cout << "  " << before << " -> " << r.after << "\n";
            changed = true;
        } else if (r.action == "unchanged") {
            std::cout << "  already " << r.after << "\n";
        } else {
            std::cout << "  " << before << " -> " << r.after << "\n";
        }
    }
    for (const auto &fix : launchFixes) {
        std::string flags;
        for (size_t i = 0; i < fix.removed.size(); ++i) {
            if (i) flags += " ";
            flags += fix.removed[i];
        }
        std::cout << "Steam Launch Options: removed " << flags << "\n";
        std::cout << "  File: " << fix.path << "\n";
    }
    if (!launchFixes.empty()) changed = true;
    // status check for remaining flags
    Collection statusColl = collectTargets();
    std::string launch = steamLaunchOptions(statusColl.homes, APPID);
    auto flags = findLaunchFlags(launch);
    if (!flags.empty()) {
        std::string flagText;
        for (size_t i = 0; i < flags.size(); ++i) {
            if (i) flagText += " ";
            flagText += flags[i];
        }
        std::cout << "Note: the Steam Launch Options for LOCKDOWN Protocol contain: "
                  << flagText << "\n";
        std::cout << "  Remove those renderer flags from the launch options.\n";
    }
    if (changed) {
        std::cout << "Close LOCKDOWN Protocol, then start it again.\n";
        std::cout << "To undo: sabyos-lockdown-fix undo  (or dx12 for DirectX 12)\n";
    }
    return 0;
}
