// sabyOS Funkstrap shared helpers (C++ / Qt5 Core, no Python).
#pragma once

#include <QtCore>
#include <pwd.h>
#include <unistd.h>
#include <sys/stat.h>

static inline QString sabyHome() {
    const QString env = QString::fromLocal8Bit(qgetenv("HOME")).trimmed();
    if (!env.isEmpty()) return env;
    struct passwd *pw = getpwuid(getuid());
    return pw && pw->pw_dir ? QString::fromLocal8Bit(pw->pw_dir) : QStringLiteral("/tmp");
}

static inline QString sabyConfigDir() {
    const QString env = QString::fromLocal8Bit(qgetenv("SABYOS_FUNKSTRAP_CONFIG_DIR")).trimmed();
    return env.isEmpty() ? sabyHome() + QStringLiteral("/.config/sabyos-funkstrap") : env;
}

static inline QString sabyConfigPath() { return sabyConfigDir() + QStringLiteral("/config.json"); }

struct FunkConfig {
    bool enabled = true;
    bool use_window_control = true;
    bool move_window_allowed = true;
    bool title_control_allowed = true;
    bool window_transparency_allowed = true;
    bool can_game_change_color = false;
    bool wallpaper_control = false;
    bool desktop_control = false;
    bool window_allow_all = false;
    QList<qint64> allowed;
    QList<qint64> blocked;
    int window_read_fps = 60;

    QJsonObject toJson() const {
        QJsonObject o;
        o.insert("enabled", enabled);
        o.insert("use_window_control", use_window_control);
        o.insert("move_window_allowed", move_window_allowed);
        o.insert("title_control_allowed", title_control_allowed);
        o.insert("window_transparency_allowed", window_transparency_allowed);
        o.insert("can_game_change_color", can_game_change_color);
        o.insert("wallpaper_control", wallpaper_control);
        o.insert("desktop_control", desktop_control);
        o.insert("window_allow_all", window_allow_all);
        QJsonArray a, b;
        for (qint64 v : allowed) a.append(v);
        for (qint64 v : blocked) b.append(v);
        o.insert("window_allowed_universes", a);
        o.insert("window_blocked_universes", b);
        o.insert("window_read_fps", window_read_fps);
        return o;
    }
};

static inline QString jsonEscape(const QString &s) {
    QString out;
    out.reserve(s.size() + 2);
    for (const QChar c : s) {
        const ushort u = c.unicode();
        switch (u) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (u < 0x20) out += QString("\\u%1").arg(u, 4, 16, QChar('0'));
                else out += c;
        }
    }
    return out;
}

// Dump JSON like Python json.dumps(value, indent=2, sort_keys=True).
static inline void dumpJsonValue(QString &out, const QJsonValue &v, int depth) {
    const QString pad(depth * 2, ' ');
    const QString padInner((depth + 1) * 2, ' ');
    if (v.isUndefined() || v.isNull()) { out += "null"; return; }
    if (v.isBool()) { out += v.toBool() ? "true" : "false"; return; }
    if (v.isDouble()) {
        const double d = v.toDouble();
        if (qIsFinite(d) && d == qFloor(d) && qAbs(d) < 9.0e15)
            out += QString::number((qlonglong)d);
        else
            out += QString::number(d, 'g', 15);
        return;
    }
    if (v.isString()) {
        out += '"' + jsonEscape(v.toString()) + '"';
        return;
    }
    if (v.isArray()) {
        const QJsonArray arr = v.toArray();
        if (arr.isEmpty()) { out += "[]"; return; }
        out += "[\n";
        for (int i = 0; i < arr.size(); ++i) {
            out += padInner;
            dumpJsonValue(out, arr.at(i), depth + 1);
            if (i + 1 < arr.size()) out += ",";
            out += "\n";
        }
        out += pad + "]";
        return;
    }
    if (v.isObject()) {
        const QJsonObject obj = v.toObject();
        if (obj.isEmpty()) { out += "{}"; return; }
        QStringList keys = obj.keys();
        keys.sort();
        out += "{\n";
        for (int i = 0; i < keys.size(); ++i) {
            out += padInner + '"' + jsonEscape(keys.at(i)) + "\": ";
            dumpJsonValue(out, obj.value(keys.at(i)), depth + 1);
            if (i + 1 < keys.size()) out += ",";
            out += "\n";
        }
        out += pad + "}";
    }
}

static inline QString dumpJson(const QJsonValue &v) {
    QString out;
    dumpJsonValue(out, v, 0);
    return out;
}

static inline QList<qint64> cleanIdsValue(const QJsonValue &v) {
    QList<qint64> out;
    if (!v.isArray()) return out;
    for (const QJsonValue &item : v.toArray()) {
        const QString s = item.isString() ? item.toString().trimmed()
                                          : QString::number(item.toDouble());
        bool ok = false;
        const qint64 n = s.toLongLong(&ok);
        if (ok && n > 0 && !out.contains(n)) out.append(n);
    }
    return out;
}

static inline QList<qint64> cleanIdsText(const QString &text) {
    QList<qint64> out;
    static const QRegularExpression sep(QStringLiteral("[\\s,;]+"));
    for (const QString &raw : text.split(sep, Qt::SkipEmptyParts)) {
        const QString item = raw.trimmed();
        if (item.isEmpty()) continue;
        bool ok = false;
        const qint64 n = item.toLongLong(&ok);
        if (ok && n > 0 && !out.contains(n)) out.append(n);
    }
    return out;
}

static inline FunkConfig normalizeConfig(const QJsonObject &raw) {
    FunkConfig c;
    auto flag = [&](const char *key, bool &dst) {
        if (raw.contains(QLatin1String(key))) {
            const QJsonValue v = raw.value(QLatin1String(key));
            if (v.isBool()) dst = v.toBool();
            else if (v.isDouble()) dst = v.toDouble() != 0.0;
            else if (v.isString()) dst = !v.toString().isEmpty() && v.toString() != "0" && v.toString().toLower() != "false";
            else dst = false;
        }
    };
    flag("enabled", c.enabled);
    flag("use_window_control", c.use_window_control);
    flag("move_window_allowed", c.move_window_allowed);
    flag("title_control_allowed", c.title_control_allowed);
    flag("window_transparency_allowed", c.window_transparency_allowed);
    flag("can_game_change_color", c.can_game_change_color);
    flag("wallpaper_control", c.wallpaper_control);
    flag("desktop_control", c.desktop_control);
    flag("window_allow_all", c.window_allow_all);
    if (raw.contains("window_allowed_universes"))
        c.allowed = cleanIdsValue(raw.value("window_allowed_universes"));
    if (raw.contains("window_blocked_universes"))
        c.blocked = cleanIdsValue(raw.value("window_blocked_universes"));
    const QJsonValue fps = raw.value("window_read_fps");
    if (fps.isDouble()) {
        int n = (int)fps.toDouble();
        if (n < 1) n = 1;
        if (n > 240) n = 240;
        c.window_read_fps = n;
    } else if (fps.isString()) {
        bool ok = false;
        int n = fps.toString().toInt(&ok);
        if (!ok) n = 60;
        if (n < 1) n = 1;
        if (n > 240) n = 240;
        c.window_read_fps = n;
    }
    return c;
}

// (saveConfig defined below)
static inline bool saveConfig(const FunkConfig &cfg, QString *error = nullptr) {
    const QString dir = sabyConfigDir();
    const QString path = sabyConfigPath();
    if (!QDir().mkpath(dir)) {
        if (error) *error = QStringLiteral("cannot create %1").arg(dir);
        return false;
    }
    const QByteArray data = (dumpJson(QJsonValue(cfg.toJson())) + "\n").toUtf8();
    const QString tmp = path + QStringLiteral(".sabyos-tmp");
    QFile f(tmp);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) *error = f.errorString();
        return false;
    }
    if (f.write(data) != data.size()) {
        if (error) *error = f.errorString();
        f.close();
        QFile::remove(tmp);
        return false;
    }
    f.close();
    ::chmod(QFile::encodeName(tmp).constData(), 0600);
    if (::rename(QFile::encodeName(tmp).constData(), QFile::encodeName(path).constData()) != 0) {
        if (error) *error = QString::fromLocal8Bit(strerror(errno));
        QFile::remove(tmp);
        return false;
    }
    return true;
}

static inline FunkConfig loadConfig(bool create = true) {
    FunkConfig cfg;
    QFile f(sabyConfigPath());
    if (f.open(QIODevice::ReadOnly)) {
        const QByteArray data = f.readAll();
        f.close();
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
        if (pe.error == QJsonParseError::NoError && doc.isObject())
            cfg = normalizeConfig(doc.object());
    }
    if (create && !QFile::exists(sabyConfigPath()))
        saveConfig(cfg);
    return cfg;
}
