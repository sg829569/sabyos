// sabyOS installed-fix helper: JSON policy edit, dpkg status merge and
// Firefox profile download prefs repair. C++ only, no Python and no Qt.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>

using std::string;
using std::vector;

static bool readFile(const string &path, string &out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

static bool writePreserve(const string &path, const string &data, const struct stat *oldst) {
    string tmp = path + ".sabyos-fix.tmp";
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(data.data(), (std::streamsize)data.size());
    out.close();
    if (!out) { ::unlink(tmp.c_str()); return false; }
    if (oldst) {
        if (::chown(tmp.c_str(), oldst->st_uid, oldst->st_gid) != 0) { /* ignore */ }
        ::chmod(tmp.c_str(), oldst->st_mode & 07777);
    }
    if (::rename(tmp.c_str(), path.c_str()) != 0) {
        ::unlink(tmp.c_str());
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Tiny JSON value, parser and pretty printer (2 spaces, like json.dumps)
// ---------------------------------------------------------------------------
struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool b = false;
    string num;
    string s;
    vector<Json> a;
    vector<std::pair<string, Json>> o;

    static Json makeObj() { Json j; j.type = Obj; return j; }
    static Json makeArr() { Json j; j.type = Arr; return j; }
    static Json makeStr(const string &v) { Json j; j.type = Str; j.s = v; return j; }
    static Json makeBool(bool v) { Json j; j.type = Bool; j.b = v; return j; }
    static Json makeNum(long long v) { Json j; j.type = Num; j.num = std::to_string(v); return j; }

    Json *find(const string &key) {
        if (type != Obj) return nullptr;
        for (auto &kv : o) if (kv.first == key) return &kv.second;
        return nullptr;
    }
    const Json *find(const string &key) const {
        if (type != Obj) return nullptr;
        for (const auto &kv : o) if (kv.first == key) return &kv.second;
        return nullptr;
    }
    Json &set(const string &key, const Json &val) {
        if (type != Obj) { type = Obj; o.clear(); }
        for (auto &kv : o) if (kv.first == key) { kv.second = val; return kv.second; }
        o.push_back({key, val});
        return o.back().second;
    }
    void erase(const string &key) {
        if (type != Obj) return;
        o.erase(std::remove_if(o.begin(), o.end(), [&](const std::pair<string, Json> &kv) {
            return kv.first == key;
        }), o.end());
    }
};

struct JParser {
    const string &t;
    size_t i = 0;
    explicit JParser(const string &text) : t(text) {}

    void ws() {
        while (i < t.size() && (t[i] == ' ' || t[i] == '\t' || t[i] == '\n' || t[i] == '\r')) ++i;
    }
    bool parse(Json &out, bool top = true) {
        ws();
        if (i >= t.size()) return false;
        char c = t[i];
        if (c == '{') {
            ++i;
            out = Json::makeObj();
            ws();
            if (i < t.size() && t[i] == '}') { ++i; return true; }
            while (i < t.size()) {
                ws();
                string key;
                if (i >= t.size() || t[i] != '"' || !parseString(key)) return false;
                ws();
                if (i >= t.size() || t[i] != ':') return false;
                ++i;
                Json val;
                if (!parse(val, false)) return false;
                out.set(key, val);
                ws();
                if (i < t.size() && t[i] == ',') { ++i; continue; }
                if (i < t.size() && t[i] == '}') { ++i; return true; }
                return false;
            }
            return false;
        }
        if (c == '[') {
            ++i;
            out = Json::makeArr();
            ws();
            if (i < t.size() && t[i] == ']') { ++i; return true; }
            while (i < t.size()) {
                Json val;
                if (!parse(val, false)) return false;
                out.a.push_back(val);
                ws();
                if (i < t.size() && t[i] == ',') { ++i; continue; }
                if (i < t.size() && t[i] == ']') { ++i; return true; }
                return false;
            }
            return false;
        }
        if (c == '"') {
            string s;
            if (!parseString(s)) return false;
            out = Json::makeStr(s);
            return true;
        }
        if (t.compare(i, 4, "true") == 0) { out = Json::makeBool(true); i += 4; return true; }
        if (t.compare(i, 5, "false") == 0) { out = Json::makeBool(false); i += 5; return true; }
        if (t.compare(i, 4, "null") == 0) { out = Json(); i += 4; return true; }
        size_t start = i;
        if (t[i] == '-') ++i;
        while (i < t.size() && ((t[i] >= '0' && t[i] <= '9') || t[i] == '.' || t[i] == 'e' || t[i] == 'E' || t[i] == '+' || t[i] == '-')) ++i;
        if (i == start) return false;
        out = Json();
        out.type = Json::Num;
        out.num = t.substr(start, i - start);
        return true;
    }
    bool parseString(string &out) {
        if (i >= t.size() || t[i] != '"') return false;
        ++i;
        out.clear();
        while (i < t.size()) {
            char c = t[i++];
            if (c == '"') return true;
            if (c == '\\') {
                if (i >= t.size()) return false;
                char e = t[i++];
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        if (i + 4 > t.size()) return false;
                        unsigned cp = 0;
                        for (int k = 0; k < 4; ++k) {
                            char h = t[i++];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                            else return false;
                        }
                        if (cp < 0x80) out += (char)cp;
                        else if (cp < 0x800) {
                            out += (char)(0xC0 | (cp >> 6));
                            out += (char)(0x80 | (cp & 0x3F));
                        } else {
                            out += (char)(0xE0 | (cp >> 12));
                            out += (char)(0x80 | ((cp >> 6) & 0x3F));
                            out += (char)(0x80 | (cp & 0x3F));
                        }
                        break;
                    }
                    default: return false;
                }
            } else {
                out += c;
            }
        }
        return false;
    }
};

static string jsonEscape(const string &s) {
    string out = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += (char)c;
                }
        }
    }
    out += "\"";
    return out;
}

static void jsonDump(const Json &j, string &out, int indent) {
    auto pad = [&](int n) {
        out.append((size_t)n * 2, ' ');
    };
    switch (j.type) {
        case Json::Null: out += "null"; break;
        case Json::Bool: out += j.b ? "true" : "false"; break;
        case Json::Num: out += j.num.empty() ? "0" : j.num; break;
        case Json::Str: out += jsonEscape(j.s); break;
        case Json::Arr:
            if (j.a.empty()) { out += "[]"; break; }
            out += "[\n";
            for (size_t k = 0; k < j.a.size(); ++k) {
                pad(indent + 1);
                jsonDump(j.a[k], out, indent + 1);
                if (k + 1 < j.a.size()) out += ",";
                out += "\n";
            }
            pad(indent);
            out += "]";
            break;
        case Json::Obj:
            if (j.o.empty()) { out += "{}"; break; }
            out += "{\n";
            for (size_t k = 0; k < j.o.size(); ++k) {
                pad(indent + 1);
                out += jsonEscape(j.o[k].first);
                out += ": ";
                jsonDump(j.o[k].second, out, indent + 1);
                if (k + 1 < j.o.size()) out += ",";
                out += "\n";
            }
            pad(indent);
            out += "}";
            break;
    }
}

static bool loadObj(const string &path, Json &data) {
    string text;
    if (readFile(path, text)) {
        JParser p(text);
        Json parsed;
        if (p.parse(parsed, true) && parsed.type == Json::Obj) {
            data = parsed;
            return true;
        }
    }
    data = Json::makeObj();
    return false;
}

static Json &childObject(Json &parent, const string &key) {
    Json *p = parent.find(key);
    if (!p || p->type != Json::Obj) {
        Json obj = Json::makeObj();
        return parent.set(key, obj);
    }
    return *p;
}

static Json prefObj(const Json &value, const string &status) {
    Json p = Json::makeObj();
    p.set("Value", value);
    p.set("Status", Json::makeStr(status));
    return p;
}

static int cmdPolicyExtension(const string &path, const string &extId, const string &xpiRel) {
    Json data;
    loadObj(path, data);
    Json &policies = childObject(data, "policies");
    Json &es = childObject(policies, "ExtensionSettings");
    {
        Json want = Json::makeObj();
        want.set("installation_mode", Json::makeStr("force_installed"));
        want.set("install_url", Json::makeStr("file:///" + xpiRel));
        es.set(extId, want);
    }
    Json &pr = childObject(policies, "Preferences");
    pr.set("network.protocol-handler.external.sabyos", prefObj(Json::makeBool(true), "default"));
    pr.set("network.protocol-handler.warn-external.sabyos", prefObj(Json::makeBool(false), "default"));
    pr.set("browser.download.folderList", prefObj(Json::makeNum(1), "default"));
    pr.set("browser.download.useDownloadDir", prefObj(Json::makeBool(true), "locked"));
    pr.set("browser.download.start_downloads_in_tmp_dir", prefObj(Json::makeBool(true), "default"));
    pr.set("browser.download.alwaysOpenPanel", prefObj(Json::makeBool(true), "default"));
    pr.set("browser.download.always_ask_before_handling_new_types", prefObj(Json::makeBool(false), "default"));
    pr.set("widget.use-xdg-desktop-portal.file-picker", prefObj(Json::makeNum(0), "locked"));
    pr.set("widget.use-xdg-desktop-portal.open-uri", prefObj(Json::makeNum(0), "locked"));
    string out;
    jsonDump(data, out, 0);
    out += "\n";
    std::fwrite(out.data(), 1, out.size(), stdout);
    return 0;
}

static const char *SPEED_LOCKED_KEYS[] = {
    "fission.autostart", "browser.tabs.remote.autostart",
    "browser.tabs.remote.autostart.2", "dom.ipc.processCount",
    "dom.ipc.processCount.webIsolated", nullptr
};
static const char *SPEED_LOCKED_VALUES[] = {"true", "true", "true", "4", "4"};
static const char *SPEED_DEFAULT_KEYS[] = {
    "dom.ipc.processPrelaunch.enabled", "media.ffmpeg.vaapi.enabled",
    "media.hardware-video-decoding.enabled", "media.rdd-ffmpeg.enabled",
    "browser.cache.disk.capacity", "browser.cache.disk.smart_size.enabled",
    "browser.cache.memory.capacity", "media.memory_cache_max_size",
    "media.memory_caches_combined_limit_kb", "nglayout.initialpaint.delay",
    "nglayout.initialpaint.delay.cache", "browser.sessionhistory.max_total_viewers",
    "toolkit.telemetry.unified", "toolkit.telemetry.enabled",
    "datareporting.healthreport.uploadEnabled", "app.shield.optoutstudies.enabled",
    "browser.discovery.enabled", "extensions.pocket.enabled",
    "browser.newtabpage.activity-stream.showSponsored",
    "browser.newtabpage.activity-stream.showSponsoredTopSites",
    "browser.urlbar.quicksuggest.enabled", "browser.urlbar.merino.enabled",
    "browser.tabs.unloadOnLowMemory", "browser.tabs.min_inactive_duration_before_unload",
    "browser.low_commit_space_threshold_mb", "browser.tabs.animate",
    "toolkit.cosmeticAnimations.enabled", "browser.sessionstore.max_tabs_undo",
    "browser.sessionstore.max_windows_undo", "browser.sessionstore.interval", nullptr
};
static const char *SPEED_DEFAULT_VALUES[] = {
    "true", "true", "true", "true", "512000", "false", "65536", "65536",
    "262144", "0", "0", "-1", "false", "false", "false", "false", "false",
    "false", "false", "false", "false", "false", "true", "120000", "512",
    "false", "false", "5", "1", "600000"
};
static const char *OLD_SINGLE_PROCESS[] = {
    "dom.ipc.processCount.file", "dom.ipc.processCount.extension",
    "dom.ipc.processCount.privilegedabout", "dom.ipc.processCount.privilegedmozilla",
    "dom.ipc.processPrelaunch.fission.number", nullptr
};

static Json numOrBool(const string &s) {
    if (s == "true") return Json::makeBool(true);
    if (s == "false") return Json::makeBool(false);
    Json j;
    j.type = Json::Num;
    j.num = s;
    return j;
}

static int cmdPolicySpeed(const string &path) {
    Json data;
    loadObj(path, data);
    Json &policies = childObject(data, "policies");
    Json &prefs = childObject(policies, "Preferences");
    for (int k = 0; SPEED_LOCKED_KEYS[k]; ++k) prefs.erase(SPEED_LOCKED_KEYS[k]);
    for (int k = 0; SPEED_DEFAULT_KEYS[k]; ++k) prefs.erase(SPEED_DEFAULT_KEYS[k]);
    for (int k = 0; OLD_SINGLE_PROCESS[k]; ++k) prefs.erase(OLD_SINGLE_PROCESS[k]);
    for (int k = 0; SPEED_LOCKED_KEYS[k]; ++k)
        prefs.set(SPEED_LOCKED_KEYS[k], prefObj(numOrBool(SPEED_LOCKED_VALUES[k]), "locked"));
    for (int k = 0; SPEED_DEFAULT_KEYS[k]; ++k)
        prefs.set(SPEED_DEFAULT_KEYS[k], prefObj(numOrBool(SPEED_DEFAULT_VALUES[k]), "default"));
    string out;
    jsonDump(data, out, 0);
    out += "\n";
    std::fwrite(out.data(), 1, out.size(), stdout);
    return 0;
}

// ---------------------------------------------------------------------------
// dpkg status merge: print merged file if stanzas are missing, else exit 1
// ---------------------------------------------------------------------------
struct Stanza { string block; string pkg; string arch; };

static vector<Stanza> parseStanzas(const string &text, string &normalized) {
    normalized = text;
    for (size_t p = 0; (p = normalized.find("\r\n", p)) != string::npos; ) normalized.replace(p, 2, "\n");
    vector<Stanza> out;
    size_t pos = 0;
    while (pos <= normalized.size()) {
        size_t sep = normalized.find("\n\n", pos);
        string block = sep == string::npos ? normalized.substr(pos) : normalized.substr(pos, sep - pos);
        if (!sep && block.empty() && pos == normalized.size()) break;
        bool nonblank = false;
        for (char c : block) if (c != ' ' && c != '\t' && c != '\n' && c != '\r') { nonblank = true; break; }
        if (nonblank) {
            Stanza st;
            st.block = block;
            std::istringstream ss(block);
            string line;
            while (std::getline(ss, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.rfind("Package:", 0) == 0) {
                    string v = line.substr(8);
                    size_t a = v.find_first_not_of(" \t");
                    st.pkg = a == string::npos ? "" : v.substr(a);
                    size_t e = st.pkg.find_last_not_of(" \t");
                    if (e != string::npos) st.pkg = st.pkg.substr(0, e + 1);
                } else if (line.rfind("Architecture:", 0) == 0) {
                    string v = line.substr(13);
                    size_t a = v.find_first_not_of(" \t");
                    st.arch = a == string::npos ? "" : v.substr(a);
                    size_t e = st.arch.find_last_not_of(" \t");
                    if (e != string::npos) st.arch = st.arch.substr(0, e + 1);
                }
            }
            out.push_back(st);
        }
        if (sep == string::npos) break;
        pos = sep + 2;
    }
    return out;
}

static string rstripChars(string s, const string &chars) {
    while (!s.empty() && chars.find(s.back()) != string::npos) s.pop_back();
    return s;
}
static string stripNewlines(string s) {
    while (!s.empty() && s.front() == '\n') s.erase(s.begin());
    while (!s.empty() && s.back() == '\n') s.pop_back();
    return s;
}

static int cmdDpkgStatus(const string &statusPath, const string &oldPath) {
    string status, old;
    if (!readFile(statusPath, status) || !readFile(oldPath, old)) return 1;
    string normStatus, normOld;
    vector<Stanza> cur = parseStanzas(status, normStatus);
    vector<Stanza> prev = parseStanzas(old, normOld);
    if (status.empty() || cur.empty() || prev.empty()) return 1;
    std::map<string, bool> have;
    for (const Stanza &s : cur)
        if (!s.pkg.empty()) have[s.pkg + "\x1f" + s.arch] = true;
    vector<string> missing;
    for (const Stanza &s : prev) {
        if (s.pkg.empty()) continue;
        string key = s.pkg + "\x1f" + s.arch;
        if (!have.count(key)) {
            have[key] = true;
            missing.push_back(s.block);
        }
    }
    if (missing.empty()) return 1;
    string merged = rstripChars(status, "\n") + "\n\n";
    for (size_t k = 0; k < missing.size(); ++k) {
        if (k) merged += "\n\n";
        merged += stripNewlines(missing[k]);
    }
    merged += "\n";
    std::fwrite(merged.data(), 1, merged.size(), stdout);
    return 0;
}

// ---------------------------------------------------------------------------
// Firefox prefs.js download prefs (Hotfix 48/62)
// ---------------------------------------------------------------------------
static bool isDirWritableBy(const string &path, uid_t uid) {
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) return false;
    return S_ISDIR(st.st_mode) && st.st_uid == uid && (st.st_mode & S_IWUSR);
}

static int cmdFirefoxPrefs(const string &path, const string &home, const string &uidStr) {
    uid_t uid = 0;
    for (char c : uidStr) if (c >= '0' && c <= '9') uid = uid * 10 + (uid_t)(c - '0');
    string text;
    struct stat st;
    if (::stat(path.c_str(), &st) != 0 || !readFile(path, text)) return 1;
    string out = text;
    // folderList value
    std::string::size_type pos = out.find("user_pref(\"browser.download.folderList\",");
    if (pos != string::npos) {
        size_t p = pos + std::strlen("user_pref(\"browser.download.folderList\",");
        while (p < out.size() && (out[p] == ' ' || out[p] == '\t')) ++p;
        size_t d = p;
        while (d < out.size() && out[d] >= '0' && out[d] <= '9') ++d;
        if (d > p) {
            string value = out.substr(p, d - p);
            bool wantOne = (value != "1" && value != "2");
            if (value == "2") {
                wantOne = true;
                // find download dir pref
                string marker = "user_pref(\"browser.download.dir\",";
                size_t mp = out.find(marker);
                if (mp != string::npos) {
                    size_t q = out.find('"', mp + marker.size());
                    if (q != string::npos) {
                        ++q;
                        string raw;
                        while (q < out.size()) {
                            char c = out[q];
                            if (c == '\\' && q + 1 < out.size()) { raw += c; raw += out[q + 1]; q += 2; continue; }
                            if (c == '"') break;
                            raw += c;
                            ++q;
                        }
                        string target;
                        for (size_t i = 0; i < raw.size(); ++i) {
                            if (raw[i] == '\\' && i + 1 < raw.size() && raw[i + 1] == '\\') { target += '\\'; ++i; }
                            else target += raw[i];
                        }
                        if (target.rfind("~/", 0) == 0) target = home + "/" + target.substr(2);
                        if (!target.empty() && isDirWritableBy(target, uid)) wantOne = false;
                    }
                }
            }
            if (wantOne) {
                string repl = "user_pref(\"browser.download.folderList\", 1);";
                // replace from 'pos' through the matching `);`
                size_t end = out.find(");", pos);
                if (end != string::npos) {
                    out.replace(pos, end + 2 - pos, repl);
                }
            }
        }
    }
    auto replaceAll = [&](const string &from, const string &to) {
        string res;
        res.reserve(out.size());
        size_t start = 0, at;
        while ((at = out.find(from, start)) != string::npos) {
            res.append(out, start, at - start);
            res += to;
            start = at + from.size();
        }
        res.append(out, start, out.size() - start);
        if (res != out) out.swap(res);
    };
    replaceAll("user_pref(\"browser.download.useDownloadDir\", false);",
               "user_pref(\"browser.download.useDownloadDir\", true);");
    replaceAll("user_pref(\"browser.download.always_ask_before_handling_new_types\", true);",
               "user_pref(\"browser.download.always_ask_before_handling_new_types\", false);");
    // Hotfix 71: repair the XDG portal file picker prefs (file dialogs hung).
    auto setPortalPref = [&](const string &key, const string &val) {
        const string head = "user_pref(\"" + key + "\",";
        bool found = false;
        size_t pos = 0;
        while ((pos = out.find(head, pos)) != string::npos) {
            found = true;
            size_t v = pos + head.size();
            while (v < out.size() && (out[v] == ' ' || out[v] == '\t')) ++v;
            size_t e = out.find(");", v);
            if (e == string::npos) { pos += head.size(); continue; }
            string cur = out.substr(v, e - v);
            size_t a = cur.find_first_not_of(" \t");
            size_t b = cur.find_last_not_of(" \t");
            cur = (a == string::npos) ? string() : cur.substr(a, b - a + 1);
            if (cur != val) out.replace(v, e - v, val);
            pos = v + val.size() + 3;
        }
        if (!found) {
            if (!out.empty() && out.back() != '\n') out += "\n";
            out += "user_pref(\"" + key + "\", " + val + ");\n";
        }
    };
    setPortalPref("widget.use-xdg-desktop-portal.file-picker", "0");
    setPortalPref("widget.use-xdg-desktop-portal.open-uri", "0");
    if (out == text) return 1;
    return writePreserve(path, out, &st) ? 0 : 1;
}

// ---------------------------------------------------------------------------
// Minimal Valve KeyValues (VDF) text editor (Hotfix 72)
// ---------------------------------------------------------------------------

struct VdfTok {
    enum Kind { Str, Open, Close } kind = Str;
    string s;
    size_t start = 0;
    size_t end = 0;
};

static void vdfTokenize(const string &text, vector<VdfTok> &out) {
    size_t i = 0, n = text.size();
    if (n >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF)
        i = 3;
    while (i < n) {
        unsigned char c = (unsigned char)text[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { ++i; continue; }
        if (c == '/' && i + 1 < n && text[i + 1] == '/') {
            while (i < n && text[i] != '\n') ++i;
            continue;
        }
        if (c == '{' || c == '}') {
            VdfTok t;
            t.kind = c == '{' ? VdfTok::Open : VdfTok::Close;
            t.start = i;
            t.end = i + 1;
            out.push_back(t);
            ++i;
            continue;
        }
        if (c == '"') {
            size_t s = i++;
            string buf;
            while (i < n && text[i] != '"') {
                if (text[i] == '\\' && i + 1 < n) {
                    char e = text[i + 1];
                    if (e == 'n') buf += '\n';
                    else if (e == 't') buf += '\t';
                    else if (e == 'r') buf += '\r';
                    else buf += e;
                    i += 2;
                } else {
                    buf += text[i++];
                }
            }
            if (i < n) ++i;
            VdfTok t;
            t.kind = VdfTok::Str;
            t.s = buf;
            t.start = s;
            t.end = i;
            out.push_back(t);
            continue;
        }
        size_t s = i;
        while (i < n) {
            char d = text[i];
            if (d == ' ' || d == '\t' || d == '\r' || d == '\n' || d == '{' ||
                d == '}' || d == '"')
                break;
            ++i;
        }
        if (i == s) { ++i; continue; }
        VdfTok t;
        t.kind = VdfTok::Str;
        t.s = text.substr(s, i - s);
        t.start = s;
        t.end = i;
        out.push_back(t);
    }
}

static bool vdfMatchClose(const vector<VdfTok> &t, size_t open, size_t &close) {
    int depth = 0;
    for (size_t i = open; i < t.size(); ++i) {
        if (t[i].kind == VdfTok::Open) {
            ++depth;
        } else if (t[i].kind == VdfTok::Close) {
            if (--depth == 0) { close = i; return true; }
        }
    }
    return false;
}

// Find a direct child block named `name` in the token range [begin, end).
static bool vdfFindChildBlock(const vector<VdfTok> &t, size_t begin, size_t end,
                              const string &name, size_t &open, size_t &close) {
    size_t i = begin;
    while (i < end) {
        if (t[i].kind != VdfTok::Str) return false;
        const size_t k = i++;
        if (i >= end) return false;
        if (t[i].kind == VdfTok::Open) {
            size_t c = 0;
            if (!vdfMatchClose(t, i, c) || c >= end) return false;
            if (t[k].s == name) { open = i; close = c; return true; }
            i = c + 1;
        } else if (t[i].kind == VdfTok::Str) {
            ++i;
        } else {
            return false;
        }
    }
    return false;
}

// Find a direct child string value named `name` in the token range.
static bool vdfFindStringChild(const vector<VdfTok> &t, size_t begin, size_t end,
                               const string &name, size_t &keyIdx, size_t &valIdx) {
    size_t i = begin;
    while (i < end) {
        if (t[i].kind != VdfTok::Str) return false;
        const size_t k = i++;
        if (i >= end) return false;
        if (t[i].kind == VdfTok::Open) {
            size_t c = 0;
            if (!vdfMatchClose(t, i, c) || c >= end) return false;
            i = c + 1;
        } else if (t[i].kind == VdfTok::Str) {
            if (t[k].s == name) { keyIdx = k; valIdx = i; return true; }
            ++i;
        } else {
            return false;
        }
    }
    return false;
}

static string vdfQuote(const string &s) {
    string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    out += '"';
    return out;
}

static string vdfInsertLine(const string &text, const VdfTok &closeTok,
                            const string &lineText) {
    size_t ls = closeTok.start;
    while (ls > 0 && text[ls - 1] != '\n') --ls;
    bool onlyWs = true;
    for (size_t i = ls; i < closeTok.start; ++i) {
        if (text[i] != ' ' && text[i] != '\t' && text[i] != '\r') {
            onlyWs = false;
            break;
        }
    }
    if (onlyWs) {
        const string indent = text.substr(ls, closeTok.start - ls);
        return text.substr(0, ls) + indent + "\t" + lineText + "\n" + text.substr(ls);
    }
    return text.substr(0, closeTok.start) + "\n" + lineText + "\n" +
           text.substr(closeTok.start);
}

static void vdfBackup(const string &path, const string &text, const struct stat &st) {
    const string bak = path + ".sabyos-backup";
    struct stat bst;
    if (::stat(bak.c_str(), &bst) == 0) return;
    std::ofstream out(bak, std::ios::binary | std::ios::trunc);
    if (!out) return;
    out.write(text.data(), (std::streamsize)text.size());
    out.close();
    if (!out) { ::unlink(bak.c_str()); return; }
    if (::chown(bak.c_str(), st.st_uid, st.st_gid) != 0) { /* ignore */ }
    ::chmod(bak.c_str(), st.st_mode & 07777);
}

// vdf-set FILE VALUE BLOCKKEY... VALUEKEY
// Return 0 when the file changed, 1 when it was already set, 2 on error.
static int cmdVdfSet(const string &path, const string &value,
                     const vector<string> &keys) {
    if (keys.size() < 2) return 2;
    string text;
    if (!readFile(path, text)) return 2;
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) return 2;
    vector<VdfTok> tokens;
    vdfTokenize(text, tokens);
    size_t open = 0, close = 0;
    if (!vdfFindChildBlock(tokens, 0, tokens.size(), keys[0], open, close)) return 2;
    size_t begin = open + 1, end = close, blockClose = close;
    for (size_t k = 1; k + 1 < keys.size(); ++k) {
        size_t o = 0, c = 0;
        if (!vdfFindChildBlock(tokens, begin, end, keys[k], o, c)) return 2;
        begin = o + 1;
        end = c;
        blockClose = c;
    }
    const string &valKey = keys.back();
    size_t ki = 0, vi = 0;
    if (vdfFindStringChild(tokens, begin, end, valKey, ki, vi)) {
        if (tokens[vi].s == value) return 1;
        const string out = text.substr(0, tokens[vi].start) + vdfQuote(value) +
                           text.substr(tokens[vi].end);
        vdfBackup(path, text, st);
        return writePreserve(path, out, &st) ? 0 : 2;
    }
    // Refuse to add a duplicate key when the name is used by a block.
    size_t o = 0, c = 0;
    if (vdfFindChildBlock(tokens, begin, end, valKey, o, c)) return 2;
    const string line = vdfQuote(valKey) + "\t\t" + vdfQuote(value);
    const string out = vdfInsertLine(text, tokens[blockClose], line);
    vdfBackup(path, text, st);
    return writePreserve(path, out, &st) ? 0 : 2;
}

int main(int argc, char **argv) {
    if (argc < 2) return 2;
    string cmd = argv[1];
    if (cmd == "policy-extension" && argc == 5)
        return cmdPolicyExtension(argv[2], argv[3], argv[4]);
    if (cmd == "policy-speed" && argc == 3)
        return cmdPolicySpeed(argv[2]);
    if (cmd == "dpkg-status" && argc == 4)
        return cmdDpkgStatus(argv[2], argv[3]);
    if (cmd == "firefox-prefs" && argc == 5)
        return cmdFirefoxPrefs(argv[2], argv[3], argv[4]);
    if (cmd == "vdf-set" && argc >= 6) {
        vector<string> keys;
        for (int i = 4; i < argc; ++i) keys.push_back(argv[i]);
        return cmdVdfSet(argv[2], argv[3], keys);
    }
    return 2;
}
