// winget for sabyOS - install Windows apps from the official Microsoft
// winget-pkgs repository with the sabyOS Wine compatibility layer.
// C++ / QtCore implementation (Hotfix 66, no Python).
#include <QtCore>
#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <stdexcept>
#include <unistd.h>
#include <sys/stat.h>

static const QString VERSION = QStringLiteral("1.2.0");
static const QString REPO = QStringLiteral("https://github.com/microsoft/winget-pkgs");
static const QString DEFAULT_RAW_BASE =
    QStringLiteral("https://raw.githubusercontent.com/microsoft/winget-pkgs/master/manifests");
static const QString DEFAULT_API_BASE =
    QStringLiteral("https://api.github.com/repos/microsoft/winget-pkgs/contents/manifests");
static const QString RUNNER_DEFAULT = QStringLiteral("/usr/local/bin/sabyos-win-runner");
static const qint64 INDEX_MAX_AGE = 24 * 3600;
static const QString UA = QStringLiteral("sabyOS-WinGet/1.0");

struct AppError : std::runtime_error {
    explicit AppError(const QString &m) : std::runtime_error(m.toStdString()), msg(m) {}
    QString msg;
};

static void out(const QString &text = QString()) {
    QByteArray b = text.toUtf8();
    b.append('\n');
    std::fwrite(b.constData(), 1, static_cast<size_t>(b.size()), stdout);
    std::fflush(stdout);
}

static void err(const QString &text) {
    QByteArray b = text.toUtf8();
    b.append('\n');
    std::fwrite(b.constData(), 1, static_cast<size_t>(b.size()), stderr);
    std::fflush(stderr);
}

static QString homeDir() {
    const QString h = QString::fromLocal8Bit(qgetenv("HOME"));
    return !h.isEmpty() ? h : QDir::homePath();
}

static QString cacheDir() { return homeDir() + "/.cache/sabyos-winget"; }
static QString stateFile() { return homeDir() + "/.local/share/sabyos-winget/installed.json"; }
static QString runnerPath() {
    const QString v = QString::fromLocal8Bit(qgetenv("SABYOS_WINGET_RUNNER")).trimmed();
    return v.isEmpty() ? RUNNER_DEFAULT : v;
}

static QString rawBase() {
    const QString v = QString::fromLocal8Bit(qgetenv("SABYOS_WINGET_RAW_BASE")).trimmed();
    return v.isEmpty() ? DEFAULT_RAW_BASE : v;
}

static QString apiBase() {
    const QString v = QString::fromLocal8Bit(qgetenv("SABYOS_WINGET_API_BASE")).trimmed();
    return v.isEmpty() ? DEFAULT_API_BASE : v;
}

static QStringList indexUrls() {
    const QString override = QString::fromLocal8Bit(qgetenv("SABYOS_WINGET_INDEX_URLS")).trimmed();
    if (!override.isEmpty()) return override.split('|', Qt::SkipEmptyParts);
    return {QStringLiteral("https://raw.githubusercontent.com/svrooij/winget-pkgs-index/main/index.v2.json"),
            QStringLiteral("https://github.com/svrooij/winget-pkgs-index/raw/main/index.v2.json")};
}

// ---------------------------------------------------------------------------
// HTTP with curl (no Python)
// ---------------------------------------------------------------------------
static QByteArray httpGet(const QString &url, int timeout) {
    if (url.startsWith("file://")) {
        const QString path = url.mid(7);
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) throw AppError(QStringLiteral("Could not read %1").arg(path));
        return f.readAll();
    }
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("LD_LIBRARY_PATH"));
    p.setProcessEnvironment(env);
    QStringList args;
    args << "-fsSL" << "--connect-timeout" << "20" << "--max-time"
         << QString::number(std::max(1, timeout)) << "-A" << UA << url;
    p.start(QStringLiteral("curl"), args);
    if (!p.waitForStarted(15000)) throw AppError(QStringLiteral("curl could not start: %1").arg(p.errorString()));
    if (!p.waitForFinished((timeout + 30) * 1000)) {
        p.kill();
        p.waitForFinished(2000);
        throw AppError(QStringLiteral("Download timed out"));
    }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        QString msg = QString::fromUtf8(p.readAllStandardError()).trimmed();
        if (msg.isEmpty()) msg = QStringLiteral("curl failed with exit code %1").arg(p.exitCode());
        throw AppError(msg);
    }
    return p.readAllStandardOutput();
}

static void httpGetToFile(const QString &url, const QString &dest, int timeout) {
    if (url.startsWith("file://")) {
        const QString path = url.mid(7);
        if (QFile::exists(dest)) QFile::remove(dest);
        if (!QFile::copy(path, dest)) throw AppError(QStringLiteral("Could not copy %1").arg(path));
        return;
    }
    if (QFile::exists(dest)) QFile::remove(dest);
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("LD_LIBRARY_PATH"));
    p.setProcessEnvironment(env);
    QStringList args;
    args << "-fsSL" << "--connect-timeout" << "20" << "--max-time"
         << QString::number(std::max(1, timeout)) << "-A" << UA << "-o" << dest << url;
    p.start(QStringLiteral("curl"), args);
    if (!p.waitForStarted(15000)) throw AppError(QStringLiteral("curl could not start: %1").arg(p.errorString()));
    if (!p.waitForFinished((timeout + 30) * 1000)) {
        p.kill();
        p.waitForFinished(2000);
        throw AppError(QStringLiteral("Download timed out"));
    }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        QString msg = QString::fromUtf8(p.readAllStandardError()).trimmed();
        if (msg.isEmpty()) msg = QStringLiteral("curl failed with exit code %1").arg(p.exitCode());
        throw AppError(msg);
    }
}

static QJsonValue httpJson(const QString &url, int timeout) {
    const QByteArray data = httpGet(url, timeout);
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if (pe.error != QJsonParseError::NoError) throw AppError(QStringLiteral("Invalid JSON from %1").arg(url));
    return doc.isArray() ? QJsonValue(doc.array()) : QJsonValue(doc.object());
}

static QString sha256File(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return QString();
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(&f)) return QString();
    return QString::fromLatin1(h.result().toHex());
}

// ---------------------------------------------------------------------------
// Small YAML reader (winget-pkgs manifests subset)
// ---------------------------------------------------------------------------
static QString stripComment(const QString &text) {
    QChar quote;
    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        if (!quote.isNull()) {
            if (ch == quote && (quote == QLatin1Char('\'') || i == 0 || text.at(i - 1) != QLatin1Char('\\')))
                quote = QChar();
        } else if (ch == QLatin1Char('\'') || ch == QLatin1Char('"')) {
            quote = ch;
        } else if (ch == QLatin1Char('#') && (i == 0 || text.at(i - 1).isSpace())) {
            return text.left(i).trimmed();
        }
    }
    return text.trimmed();
}

static QStringList splitInline(const QString &text) {
    QStringList parts;
    QString buf;
    QChar quote;
    int depth = 0;
    for (const QChar ch : text) {
        if (!quote.isNull()) {
            buf += ch;
            if (ch == quote) quote = QChar();
            continue;
        }
        if (ch == QLatin1Char('\'') || ch == QLatin1Char('"')) {
            quote = ch;
            buf += ch;
        } else if (ch == QLatin1Char('[') || ch == QLatin1Char('{')) {
            ++depth;
            buf += ch;
        } else if (ch == QLatin1Char(']') || ch == QLatin1Char('}')) {
            --depth;
            buf += ch;
        } else if (ch == QLatin1Char(',') && depth == 0) {
            parts.append(buf.trimmed());
            buf.clear();
        } else {
            buf += ch;
        }
    }
    if (!buf.trimmed().isEmpty()) parts.append(buf.trimmed());
    return parts;
}

static QString unquoteLiteral(const QString &value) {
    const QChar q = value.at(0);
    const QString inner = value.mid(1, value.size() - 2);
    QString out;
    for (int i = 0; i < inner.size(); ++i) {
        const QChar c = inner.at(i);
        if (c != QLatin1Char('\\') || i + 1 >= inner.size()) {
            out += c;
            continue;
        }
        const QChar n = inner.at(++i);
        switch (n.unicode()) {
        case 'n': out += QLatin1Char('\n'); break;
        case 't': out += QLatin1Char('\t'); break;
        case 'r': out += QLatin1Char('\r'); break;
        case '0': out += QChar(0); break;
        case '\\': out += QLatin1Char('\\'); break;
        case '\'': out += QLatin1Char('\''); break;
        case '"': out += QLatin1Char('"'); break;
        case 'x': {
            bool ok = false;
            const uint code = inner.mid(i + 1, 2).toUInt(&ok, 16);
            if (ok) { out += QChar(code); i += 2; }
            else return value.mid(1, value.size() - 2);
            break;
        }
        case 'u': {
            bool ok = false;
            const uint code = inner.mid(i + 1, 4).toUInt(&ok, 16);
            if (ok) { out += QChar(code); i += 4; }
            else return value.mid(1, value.size() - 2);
            break;
        }
        default:
            if (q == QLatin1Char('\'')) { out += QLatin1Char('\\'); out += n; }
            else return value.mid(1, value.size() - 2);
        }
    }
    return out;
}

static QVariant parseScalar(const QString &rawValue);

static QVariant parseInlineMap(const QString &inner) {
    QVariantMap result;
    for (const QString &part : splitInline(inner)) {
        const int idx = part.indexOf(QLatin1Char(':'));
        if (idx < 0) continue;
        QString key = part.left(idx).trimmed();
        while (key.startsWith(QLatin1Char('\'')) || key.startsWith(QLatin1Char('"'))) key.remove(0, 1);
        while (key.endsWith(QLatin1Char('\'')) || key.endsWith(QLatin1Char('"'))) key.chop(1);
        result.insert(key, parseScalar(part.mid(idx + 1)));
    }
    return result;
}

static QVariant parseScalar(const QString &rawValue) {
    const QString value = rawValue.trimmed();
    if (value.isEmpty()) return QString();
    if (value.startsWith(QLatin1Char('[')) && value.endsWith(QLatin1Char(']'))) {
        const QString inner = value.mid(1, value.size() - 2).trimmed();
        QVariantList list;
        if (!inner.isEmpty())
            for (const QString &p : splitInline(inner)) list.append(parseScalar(p));
        return list;
    }
    if (value.startsWith(QLatin1Char('{')) && value.endsWith(QLatin1Char('}'))) {
        return parseInlineMap(value.mid(1, value.size() - 2));
    }
    if ((value.startsWith(QLatin1Char('"')) && value.endsWith(QLatin1Char('"'))) ||
        (value.startsWith(QLatin1Char('\'')) && value.endsWith(QLatin1Char('\'')))) {
        if (value.size() >= 2) return unquoteLiteral(value);
        return value;
    }
    const QString low = value.toLower();
    if (low == QLatin1String("true") || low == QLatin1String("yes")) return true;
    if (low == QLatin1String("false") || low == QLatin1String("no")) return false;
    if (low == QLatin1String("null") || low == QLatin1String("~")) return QVariant();
    static const QRegularExpression intRe(QStringLiteral("^-?[0-9]+$"));
    if (intRe.match(value).hasMatch()) {
        bool ok = false;
        const qlonglong n = value.toLongLong(&ok);
        if (ok) return n;
    }
    return value;
}

struct YamlLine { int indent; QString content; };

static QVariantMap parseYaml(const QString &text) {
    QVector<YamlLine> lines;
    const QStringList rawLines = text.split(QLatin1Char('\n'));
    for (QString raw : rawLines) {
        if (raw.endsWith(QLatin1Char('\r'))) raw.chop(1);
        raw.replace(QLatin1Char('\t'), QStringLiteral("  "));
        const QString stripped = raw.trimmed();
        if (stripped.isEmpty() || stripped == QLatin1String("---") || stripped == QLatin1String("...")) continue;
        if (stripped.startsWith(QLatin1Char('#'))) continue;
        int indent = 0;
        while (indent < raw.size() && raw.at(indent) == QLatin1Char(' ')) ++indent;
        const QString content = stripComment(stripped);
        if (content.isEmpty()) continue;
        if (content.startsWith(QLatin1String("- ")) || content == QLatin1String("-")) {
            lines.append({indent, QStringLiteral("-")});
            const QString rest = content.startsWith(QLatin1String("- ")) ? content.mid(2).trimmed() : QString();
            if (!rest.isEmpty()) lines.append({indent + 2, rest});
        } else {
            lines.append({indent, content});
        }
    }
    const int n = lines.size();
    std::function<QVariant(int, int)> parseNode;
    std::function<QVariant(int &, int)> parseList;
    std::function<QVariant(int &, int)> parseMap;

    auto parseScalarRest = [&](const QString &rawRest, int &i, int indent) -> QVariant {
        const QString rest = rawRest.trimmed();
        if (rest == QLatin1String("|") || rest == QLatin1String("|-") || rest == QLatin1String("|+") ||
            rest == QLatin1String(">") || rest == QLatin1String(">-") || rest == QLatin1String(">+") ||
            rest == QLatin1String("|2") || rest == QLatin1String(">2")) {
            const bool folded = rest.startsWith(QLatin1Char('>'));
            QStringList parts;
            int j = i;
            while (j < n && lines.at(j).indent > indent) {
                parts.append(lines.at(j).content);
                ++j;
            }
            i = j;
            return parts.join(folded ? QStringLiteral(" ") : QStringLiteral("\n"));
        }
        return parseScalar(rest);
    };

    parseList = [&](int &i, int indent) -> QVariant {
        QVariantList list;
        while (i < n && lines.at(i).indent == indent && lines.at(i).content == QLatin1String("-")) {
            ++i;
            if (i < n && lines.at(i).indent > indent) {
                const int childIndent = lines.at(i).indent;
                list.append(parseNode(i, childIndent));
            } else {
                list.append(QVariant());
            }
        }
        return list;
    };

    parseMap = [&](int &i, int indent) -> QVariant {
        QVariantMap map;
        while (i < n && lines.at(i).indent == indent && lines.at(i).content != QLatin1String("-")) {
            const QString content = lines.at(i).content;
            QString key, rest;
            const int sep = content.indexOf(QLatin1String(": "));
            if (sep >= 0) {
                key = content.left(sep);
                rest = content.mid(sep + 2);
            } else if (content.endsWith(QLatin1Char(':'))) {
                key = content.left(content.size() - 1);
                rest.clear();
            } else {
                ++i;
                continue;
            }
            while (key.startsWith(QLatin1Char('\'')) || key.startsWith(QLatin1Char('"'))) key.remove(0, 1);
            while (key.endsWith(QLatin1Char('\'')) || key.endsWith(QLatin1Char('"'))) key.chop(1);
            ++i;
            QVariant value;
            if (rest.trimmed().isEmpty()) {
                if (i < n && (lines.at(i).indent > indent ||
                              (lines.at(i).indent == indent && lines.at(i).content == QLatin1String("-")))) {
                    const int childIndent = lines.at(i).indent;
                    value = parseNode(i, childIndent);
                } else {
                    value = QVariant();
                }
            } else {
                value = parseScalarRest(rest, i, indent);
            }
            map.insert(key.trimmed(), value);
        }
        return map;
    };

    parseNode = [&](int pos, int indent) -> QVariant {
        if (pos >= n) return QVariant();
        int i = pos;
        if (lines.at(i).content == QLatin1String("-")) return parseList(i, indent);
        return parseMap(i, indent);
    };

    if (lines.isEmpty()) return {};
    int i = 0;
    const QVariant result = parseNode(i, lines.at(0).indent);
    return result.type() == QVariant::Map ? result.toMap() : QVariantMap();
}

// ---------------------------------------------------------------------------
// Helpers for QVariant / JSON values
// ---------------------------------------------------------------------------
static bool isMap(const QVariant &v) { return v.type() == QVariant::Map; }
static bool isList(const QVariant &v) { return v.type() == QVariant::List; }

static bool isTruthy(const QVariant &v) {
    if (!v.isValid() || v.isNull()) return false;
    switch (v.type()) {
    case QVariant::Bool: return v.toBool();
    case QVariant::String: return !v.toString().isEmpty();
    case QVariant::Int:
    case QVariant::LongLong:
    case QVariant::UInt:
    case QVariant::ULongLong: return v.toLongLong() != 0;
    case QVariant::Double: return v.toDouble() != 0.0;
    case QVariant::List: return !v.toList().isEmpty();
    case QVariant::Map: return !v.toMap().isEmpty();
    default: return true;
    }
}

static QString variantString(const QVariant &v) {
    if (!v.isValid() || v.isNull()) return QString();
    switch (v.type()) {
    case QVariant::String: return v.toString();
    case QVariant::Bool: return v.toBool() ? QStringLiteral("True") : QStringLiteral("False");
    case QVariant::Int:
    case QVariant::LongLong:
    case QVariant::UInt:
    case QVariant::ULongLong: return QString::number(v.toLongLong());
    case QVariant::Double: return QString::number(v.toDouble(), 'g', 15);
    default: return QString();
    }
}

static QString jsonString(const QJsonObject &o, const QString &key) {
    const QJsonValue v = o.value(key);
    if (v.isString()) return v.toString();
    if (v.isDouble()) return QString::number(v.toDouble(), 'g', 15);
    if (v.isBool()) return v.toBool() ? QStringLiteral("True") : QStringLiteral("False");
    return QString();
}

static QString entryId(const QJsonObject &e) {
    QString s = jsonString(e, QStringLiteral("PackageId"));
    if (s.isEmpty()) s = jsonString(e, QStringLiteral("id"));
    return s;
}
static QString entryName(const QJsonObject &e) {
    QString s = jsonString(e, QStringLiteral("Name"));
    if (s.isEmpty()) s = jsonString(e, QStringLiteral("name"));
    if (s.isEmpty()) s = entryId(e);
    return s;
}
static QString entryVersion(const QJsonObject &e) {
    QString s = jsonString(e, QStringLiteral("Version"));
    if (s.isEmpty()) s = jsonString(e, QStringLiteral("version"));
    return s;
}

static QString percentEncode(const QString &s) {
    const QByteArray bytes = s.toUtf8();
    static const char hex[] = "0123456789ABCDEF";
    QString out;
    for (const char c : bytes) {
        const unsigned char u = static_cast<unsigned char>(c);
        if ((u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') ||
            u == '-' || u == '.' || u == '_' || u == '~') {
            out += QLatin1Char(static_cast<char>(u));
        } else {
            out += QLatin1Char('%');
            out += QLatin1Char(hex[u >> 4]);
            out += QLatin1Char(hex[u & 15]);
        }
    }
    return out;
}

static QVector<qlonglong> versionNumbers(const QString &s) {
    QVector<qlonglong> out;
    static const QRegularExpression re(QStringLiteral("\\d+"));
    auto it = re.globalMatch(s);
    while (it.hasNext()) out.append(it.next().captured(0).toLongLong());
    if (out.isEmpty()) out.append(0);
    return out;
}

// Python's _version_key returns ([numbers], version string).
static int compareVersionKey(const QString &a, const QString &b) {
    const QVector<qlonglong> an = versionNumbers(a);
    const QVector<qlonglong> bn = versionNumbers(b);
    const int n = std::max(an.size(), bn.size());
    for (int i = 0; i < n; ++i) {
        const qlonglong av = i < an.size() ? an.at(i) : 0;
        const qlonglong bv = i < bn.size() ? bn.at(i) : 0;
        if (av != bv) return av < bv ? -1 : 1;
    }
    const int c = QString::compare(a, b);
    return c < 0 ? -1 : (c > 0 ? 1 : 0);
}

static QString reprQuote(const QString &s) {
    if (s.contains(QLatin1Char('\'')) && !s.contains(QLatin1Char('"')))
        return QStringLiteral("\"") + s + QStringLiteral("\"");
    QString body = s;
    body.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    body.replace(QLatin1Char('\''), QStringLiteral("\\'"));
    return QStringLiteral("'") + body + QStringLiteral("'");
}

static QStringList splitWords(const QString &s) {
    static const QRegularExpression ws(QStringLiteral("\\s+"));
    return s.trimmed().split(ws, Qt::SkipEmptyParts);
}

static QStringList splitArgs(const QString &s) {
    // Python str.split(): whitespace, no quote grouping.
    return splitWords(s);
}

// ---------------------------------------------------------------------------
// Source index
// ---------------------------------------------------------------------------
static QString indexCachePath() { return cacheDir() + "/index.v2.json"; }

static QJsonArray loadIndex(bool force = false, bool quiet = false) {
    QDir().mkpath(cacheDir());
    const QString path = indexCachePath();
    const QFileInfo fi(path);
    bool stale = !fi.exists() || force;
    if (!stale && fi.lastModified().isValid()) {
        const qint64 age = QDateTime::currentSecsSinceEpoch() - fi.lastModified().toSecsSinceEpoch();
        if (age > INDEX_MAX_AGE) stale = true;
    }
    if (stale) {
        QString lastError = QStringLiteral("no URL tried");
        for (const QString &url : indexUrls()) {
            const QString tmp = path + ".part";
            try {
                if (!quiet) err(QStringLiteral("Updating winget package index..."));
                httpGetToFile(url, tmp, 90);
                if (QFileInfo(tmp).size() < 100000) throw AppError(QStringLiteral("index file is too small"));
                if (QFile::exists(path)) QFile::remove(path);
                if (!QFile::rename(tmp, path)) throw AppError(QStringLiteral("Could not save the winget index"));
                lastError.clear();
                break;
            } catch (const AppError &e) {
                lastError = e.msg;
                QFile::remove(tmp);
            }
        }
        if (!lastError.isEmpty() && !QFileInfo::exists(path))
            throw AppError(QStringLiteral("Cannot load the winget index: %1").arg(lastError));
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        throw AppError(QStringLiteral("The winget index file is not valid. Run winget source update."));
    const QByteArray data = f.readAll();
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &pe);
    if (pe.error != QJsonParseError::NoError) {
        f.close();
        QFile::remove(path);
        throw AppError(QStringLiteral("The winget index file is not valid. Run winget source update."));
    }
    QJsonValue value;
    if (doc.isObject()) {
        const QJsonObject obj = doc.object();
        if (obj.contains(QStringLiteral("packages")) && !obj.value(QStringLiteral("packages")).isNull() &&
            !(obj.value(QStringLiteral("packages")).isArray() && obj.value(QStringLiteral("packages")).toArray().isEmpty())) {
            value = obj.value(QStringLiteral("packages"));
        } else if (obj.contains(QStringLiteral("Packages"))) {
            value = obj.value(QStringLiteral("Packages"));
        } else if (obj.contains(QStringLiteral("packages"))) {
            value = obj.value(QStringLiteral("packages"));
        }
        // Python: data.get("packages") or data.get("Packages") or []
    } else if (doc.isArray()) {
        value = doc.array();
    }
    return value.isArray() ? value.toArray() : QJsonArray();
}

static bool findIndexEntry(const QString &packageIdIn, QJsonObject &entry) {
    const QString packageId = packageIdIn.trimmed();
    if (packageId.isEmpty()) return false;
    try {
        const QJsonArray entries = loadIndex(false, true);
        const QString lowered = packageId.toLower();
        for (const QJsonValue &v : entries) {
            if (!v.isObject()) continue;
            const QJsonObject o = v.toObject();
            if (entryId(o).toLower() == lowered) {
                entry = o;
                return true;
            }
        }
    } catch (const AppError &) {
        return false;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Manifests
// ---------------------------------------------------------------------------
static QString rawUrl(const QStringList &parts, const QString &version, const QString &filename) {
    const QString first = QString(parts.at(0).at(0)).toLower();
    QStringList encoded;
    for (const QString &p : parts) encoded.append(percentEncode(p));
    return rawBase() + QLatin1Char('/') + first + QLatin1Char('/') + encoded.join(QLatin1Char('/')) +
           QLatin1Char('/') + percentEncode(version) + QLatin1Char('/') + percentEncode(filename);
}

static QJsonArray apiContents(const QStringList &parts) {
    const QString first = QString(parts.at(0).at(0)).toLower();
    QStringList encoded;
    for (const QString &p : parts) encoded.append(percentEncode(p));
    const QString url = apiBase() + QLatin1Char('/') + first + QLatin1Char('/') +
                        encoded.join(QLatin1Char('/')) + QStringLiteral("?ref=master");
    try {
        const QJsonValue data = httpJson(url, 20);
        if (data.isArray()) return data.toArray();
    } catch (const AppError &) {
    }
    return QJsonArray();
}

static bool tryFetchYaml(const QStringList &parts, const QString &ver, const QStringList &suffixes,
                         const QString &packageId, QVariantMap &outMap, QString &outUrl) {
    for (const QString &suffix : suffixes) {
        const QString url = rawUrl(parts, ver, packageId + suffix);
        try {
            const QString text = QString::fromUtf8(httpGet(url, 25));
            if (!text.isEmpty()) {
                outMap = parseYaml(text);
                outUrl = url;
                return true;
            }
        } catch (const AppError &) {
        }
    }
    return false;
}

static QString latestVersionDir(const QStringList &names) {
    static const QRegularExpression digit(QStringLiteral("\\d"));
    QStringList versions;
    for (const QString &name : names)
        if (digit.match(name).hasMatch()) versions.append(name);
    if (versions.isEmpty()) return QString();
    std::sort(versions.begin(), versions.end(), [](const QString &a, const QString &b) {
        return compareVersionKey(a, b) < 0;
    });
    return versions.last();
}

static void resolveManifest(const QString &packageIdIn, const QString &versionIn,
                            QString &outVersion, QVariantMap &installer, QVariantMap &meta) {
    const QString packageId = packageIdIn.trimmed();
    if (packageId.isEmpty() || !packageId.contains(QLatin1Char('.')))
        throw AppError(QStringLiteral("Bad package id: %1 (example: Git.Git)").arg(reprQuote(packageId)));
    QJsonObject entry;
    const bool hasEntry = findIndexEntry(packageId, entry);
    QString resolvedVersion = versionIn;
    if (resolvedVersion.isEmpty() && hasEntry) resolvedVersion = entryVersion(entry);
    const QStringList segments = packageId.split(QLatin1Char('.'));
    QList<QStringList> candidates;
    for (int depth = segments.size(); depth >= 2; --depth)
        candidates.append(segments.mid(0, depth));

    QVariantMap instMap;
    QVariantMap localeMap;
    QStringList tried;
    bool haveInst = false;
    bool haveLocale = false;

    for (const QStringList &parts : candidates) {
        QString ver = resolvedVersion;
        if (ver.isEmpty()) {
            const QJsonArray listing = apiContents(parts);
            QStringList versions;
            for (const QJsonValue &v : listing) {
                if (!v.isObject()) continue;
                const QJsonObject o = v.toObject();
                if (jsonString(o, QStringLiteral("type")) == QLatin1String("dir")) {
                    const QString name = jsonString(o, QStringLiteral("name"));
                    if (name.contains(QRegularExpression(QStringLiteral("\\d")))) versions.append(name);
                }
            }
            if (!versions.isEmpty()) {
                std::sort(versions.begin(), versions.end(), [](const QString &a, const QString &b) {
                    return compareVersionKey(a, b) < 0;
                });
                ver = versions.last();
            } else {
                continue;
            }
        }
        QVariantMap inst;
        QString url;
        bool found = tryFetchYaml(parts, ver, {QStringLiteral(".installer.yaml"), QStringLiteral(".yaml")},
                                  packageId, inst, url);
        if (!found) {
            const QJsonArray listing = apiContents(parts);
            QStringList dirNames;
            QSet<QString> dirSet;
            for (const QJsonValue &v : listing) {
                if (!v.isObject()) continue;
                const QJsonObject o = v.toObject();
                if (jsonString(o, QStringLiteral("type")) == QLatin1String("dir")) {
                    const QString name = jsonString(o, QStringLiteral("name"));
                    dirNames.append(name);
                    dirSet.insert(name);
                }
            }
            if (!dirSet.contains(ver)) {
                const QString latest = latestVersionDir(dirNames);
                if (!latest.isEmpty()) ver = latest;
            }
            if (!ver.isEmpty())
                found = tryFetchYaml(parts, ver, {QStringLiteral(".installer.yaml"), QStringLiteral(".yaml")},
                                     packageId, inst, url);
            if (!found) {
                const QJsonArray files = apiContents(parts + QStringList{ver});
                QStringList names;
                for (const QJsonValue &v : files) {
                    if (!v.isObject()) continue;
                    const QJsonObject o = v.toObject();
                    if (jsonString(o, QStringLiteral("type")) == QLatin1String("file"))
                        names.append(jsonString(o, QStringLiteral("name")));
                }
                QString instName;
                for (const QString &n : names)
                    if (n.endsWith(QLatin1String(".installer.yaml"))) { instName = n; break; }
                if (!instName.isEmpty()) {
                    url = rawUrl(parts, ver, instName);
                    try {
                        inst = parseYaml(QString::fromUtf8(httpGet(url, 25)));
                        found = true;
                    } catch (const AppError &) {
                    }
                }
                if (found && !haveLocale) {
                    QString locName;
                    for (const QString &n : names)
                        if (n.contains(QLatin1String(".locale.en-US.yaml"))) { locName = n; break; }
                    if (locName.isEmpty())
                        for (const QString &n : names)
                            if (n.contains(QLatin1String(".locale.yaml"))) { locName = n; break; }
                    if (!locName.isEmpty()) {
                        try {
                            localeMap = parseYaml(QString::fromUtf8(httpGet(rawUrl(parts, ver, locName), 25)));
                            haveLocale = true;
                        } catch (const AppError &) {
                            localeMap.clear();
                            haveLocale = true;
                        }
                    }
                }
            }
        }
        if (found) {
            instMap = inst;
            haveInst = true;
            resolvedVersion = ver;
            break;
        }
        tried.append(parts.join(QLatin1Char('/')));
    }

    if (!haveInst) {
        throw AppError(QStringLiteral("Package %1 was not found in the official winget repository (tried %2).")
                           .arg(packageId, tried.join(QStringLiteral(", "))));
    }
    if (!haveLocale) {
        for (const QStringList &parts : candidates) {
            QVariantMap loc;
            QString locUrl;
            if (tryFetchYaml(parts, resolvedVersion,
                             {QStringLiteral(".locale.en-US.yaml"), QStringLiteral(".locale.yaml")},
                             packageId, loc, locUrl)) {
                localeMap = loc;
                haveLocale = true;
                break;
            }
        }
    }
    const bool hasInstallers = instMap.contains(QStringLiteral("Installers")) &&
                               isTruthy(instMap.value(QStringLiteral("Installers")));
    const bool hasUrl = instMap.contains(QStringLiteral("InstallerUrl")) &&
                        isTruthy(instMap.value(QStringLiteral("InstallerUrl")));
    if (!hasInstallers && !hasUrl)
        throw AppError(QStringLiteral("The installer manifest for %1 is empty.").arg(packageId));

    meta = localeMap;
    const QStringList keys = {QStringLiteral("PackageIdentifier"), QStringLiteral("PackageVersion"),
                              QStringLiteral("PackageName"), QStringLiteral("Publisher"),
                              QStringLiteral("ShortDescription"), QStringLiteral("Description"),
                              QStringLiteral("License"), QStringLiteral("HomepageUrl"),
                              QStringLiteral("Moniker"), QStringLiteral("Tags")};
    for (const QString &key : keys)
        if (!meta.contains(key) && instMap.contains(key)) meta.insert(key, instMap.value(key));
    if (!isTruthy(meta.value(QStringLiteral("PackageIdentifier")))) {
        const QVariant idv = instMap.value(QStringLiteral("PackageIdentifier"));
        meta.insert(QStringLiteral("PackageIdentifier"), isTruthy(idv) ? idv : QVariant(packageId));
    }
    if (!isTruthy(meta.value(QStringLiteral("PackageVersion")))) {
        const QVariant ver = instMap.value(QStringLiteral("PackageVersion"));
        meta.insert(QStringLiteral("PackageVersion"), isTruthy(ver) ? ver : QVariant(resolvedVersion));
    }
    if (!isTruthy(meta.value(QStringLiteral("PackageName"))))
        meta.insert(QStringLiteral("PackageName"), hasEntry ? entryName(entry) : packageId);
    outVersion = resolvedVersion;
    installer = instMap;
}

static QVariantMap selectInstaller(const QVariantMap &installer, const QString &scope) {
    QVariantList entries;
    const QVariant rawEntries = installer.value(QStringLiteral("Installers"));
    if (isList(rawEntries) && !rawEntries.toList().isEmpty())
        entries = rawEntries.toList();
    else
        entries.append(installer);
    const QString topType = variantString(installer.value(QStringLiteral("InstallerType"))).toLower();
    const QSet<QString> supported = {QStringLiteral("exe"), QStringLiteral("msi"),
                                     QStringLiteral("inno"), QStringLiteral("nullsoft"),
                                     QStringLiteral("wix"), QStringLiteral("burn"),
                                     QStringLiteral("portable"), QStringLiteral("msix")};
    const QSet<QString> blocked = {QStringLiteral("msix"), QStringLiteral("appx"),
                                   QStringLiteral("msixbundle"), QStringLiteral("appxbundle")};
    bool found = false;
    QVariantMap best;
    int bestScore = -1;
    for (const QVariant &itemVar : entries) {
        if (!isMap(itemVar)) continue;
        const QVariantMap item = itemVar.toMap();
        if (!isTruthy(item.value(QStringLiteral("InstallerUrl")))) continue;
        QString itype = variantString(item.value(QStringLiteral("InstallerType"))).toLower();
        if (itype.isEmpty()) itype = topType;
        if (itype.isEmpty()) itype = QStringLiteral("exe");
        QString arch = variantString(item.value(QStringLiteral("Architecture"))).toLower();
        if (arch.isEmpty()) arch = QStringLiteral("x64");
        if (itype == QLatin1String("zip") || blocked.contains(itype)) {
            if (itype != QLatin1String("zip")) continue;
        }
        int score = 0;
        if (supported.contains(itype)) score += 10;
        if (arch == QLatin1String("x64") || arch == QLatin1String("x86_64") ||
            arch == QLatin1String("amd64")) score += 5;
        else if (arch == QLatin1String("neutral")) score += 2;
        else if (arch == QLatin1String("arm64")) score += 0;
        else score += 1;
        if (!scope.isEmpty() && variantString(item.value(QStringLiteral("Scope"))).toLower() == scope.toLower())
            score += 3;
        if (!blocked.contains(itype)) score += 2;
        if (score > bestScore) {
            bestScore = score;
            best = item;
            found = true;
        }
    }
    if (!found)
        throw AppError(QStringLiteral("This package only has installers that Wine cannot run (for example MSIX or ARM64)."));
    if (!isTruthy(best.value(QStringLiteral("InstallerUrl"))))
        throw AppError(QStringLiteral("The installer manifest has no download URL."));
    return best;
}

static bool silentArgs(const QVariantMap &selected, QString &outSwitch) {
    const QVariant swVar = selected.value(QStringLiteral("InstallerSwitches"));
    if (!isMap(swVar)) return false;
    const QVariantMap sw = swVar.toMap();
    for (const QString &key : {QStringLiteral("Silent"), QStringLiteral("SilentWithProgress"),
                               QStringLiteral("Custom")}) {
        const QVariant v = sw.value(key);
        if (v.type() == QVariant::String && !v.toString().trimmed().isEmpty()) {
            outSwitch = v.toString().trimmed();
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// State and runner
// ---------------------------------------------------------------------------
static QJsonObject loadState() {
    QFile f(stateFile());
    if (!f.open(QIODevice::ReadOnly)) return {};
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) return {};
    return doc.object();
}

static void saveState(const QJsonObject &state) {
    const QString path = stateFile();
    QDir().mkpath(QFileInfo(path).absolutePath());
    const QString tmp = path + ".tmp";
    QFile f(tmp);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
    f.write(QJsonDocument(state).toJson(QJsonDocument::Indented));
    f.close();
    if (QFile::exists(path)) QFile::remove(path);
    QFile::rename(tmp, path);
}

static QString runnerDefault() {
    const QStringList files = {homeDir() + "/.config/sabyos/windows-runner",
                               QStringLiteral("/etc/sabyos/windows-runner")};
    for (const QString &path : files) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QString value = QString::fromUtf8(f.readAll()).trimmed().toLower();
        if (value == QLatin1String("wine") || value == QLatin1String("compat")) return value;
    }
    const QString env = QString::fromLocal8Bit(qgetenv("SABYOS_WINDOWS_RUNNER")).trimmed().toLower();
    if (env == QLatin1String("wine") || env == QLatin1String("compat")) return env;
    return QStringLiteral("wine");
}

static QString whichExecutable(const QString &name) {
    const QString pathEnv = QString::fromLocal8Bit(qgetenv("PATH"));
    for (const QString &dir : pathEnv.split(QLatin1Char(':'), Qt::KeepEmptyParts)) {
        const QString full = dir.isEmpty() ? name : dir + QLatin1Char('/') + name;
        const QFileInfo fi(full);
        if (fi.isFile() && fi.isExecutable()) return full;
    }
    return QString();
}

static bool wineFound() {
    return QFileInfo(QStringLiteral("/opt/wine-stable/bin/wine")).isFile() || !whichExecutable(QStringLiteral("wine")).isEmpty();
}

static void checkRunner() {
    if (wineFound()) {
        if (!QFileInfo(runnerPath()).isFile())
            throw AppError(QStringLiteral("sabyos-win-runner is missing. Reinstall sabyOS Windows support."));
        return;
    }
    throw AppError(QStringLiteral("Wine is not installed on this system.\n"
                                  "Install sabyOS with the 'Windows apps (Wine 11)' option ticked, or run:\n"
                                  "  sudo apt update && sudo apt install wine-stable-amd64"));
}

struct ProcResult {
    int code = 0;
    QString output;
};

static ProcResult runWine(const QString &runner, const QStringList &args, bool capture, int timeoutSec) {
    checkRunner();
    QStringList cmd;
    cmd << runnerPath() << QStringLiteral("--runner") << runner << QStringLiteral("--") << args;
    QProcess proc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (!env.contains(QStringLiteral("WINEDEBUG"))) env.insert(QStringLiteral("WINEDEBUG"), QStringLiteral("-all"));
    proc.setProcessEnvironment(env);
    if (capture) {
        proc.setProcessChannelMode(QProcess::MergedChannels);
    } else {
        proc.setProcessChannelMode(QProcess::ForwardedChannels);
        proc.setInputChannelMode(QProcess::ForwardedInputChannel);
    }
    proc.start(cmd.first(), cmd.mid(1));
    if (!proc.waitForStarted(15000))
        throw AppError(QStringLiteral("Could not run wine: %1").arg(proc.errorString()));
    if (timeoutSec > 0) {
        if (!proc.waitForFinished(timeoutSec * 1000)) {
            proc.kill();
            proc.waitForFinished(2000);
            throw AppError(QStringLiteral("wine command timed out"));
        }
    } else {
        proc.waitForFinished(-1);
    }
    ProcResult result;
    if (proc.exitStatus() != QProcess::NormalExit)
        result.code = -1;
    else
        result.code = proc.exitCode();
    if (capture) result.output = QString::fromUtf8(proc.readAllStandardOutput());
    return result;
}

static QList<QVariantMap> queryUninstallEntries(const QString &runner) {
    QList<QVariantMap> entries;
    ProcResult proc;
    try {
        proc = runWine(runner, {QStringLiteral("reg"), QStringLiteral("query"),
                                QStringLiteral("HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall"),
                                QStringLiteral("/s")}, true, 45);
    } catch (const AppError &) {
        return entries;
    }
    QVariantMap current;
    bool hasCurrent = false;
    int currentIndex = -1;
    const QStringList lines = proc.output.split(QLatin1Char('\n'));
    static const QRegularExpression sep(QStringLiteral("\\s+REG_SZ\\s+"));
    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.startsWith(QLatin1String("HKEY_"))) {
            current.clear();
            current.insert(QStringLiteral("key"), line);
            hasCurrent = true;
            currentIndex = -1;
        } else if (hasCurrent && line.contains(QLatin1String("REG_SZ"))) {
            const QRegularExpressionMatch m = sep.match(line);
            if (m.hasMatch()) {
                const QString name = line.left(m.capturedStart()).trimmed();
                const QString value = line.mid(m.capturedEnd()).trimmed();
                current.insert(name, value);
                if (name == QLatin1String("DisplayName")) {
                    entries.append(current);
                    currentIndex = entries.size() - 1;
                } else if (currentIndex >= 0) {
                    // Python appended the same dict; later fields belong to it.
                    entries[currentIndex].insert(name, value);
                }
            }
        }
    }
    return entries;
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------
static QString padRight(const QString &s, int width) {
    const int len = s.size();
    if (len >= width) return s;
    return s + QString(width - len, QLatin1Char(' '));
}

struct Args {
    QString command;
    bool info = false;
    QString query, package, id, version, scope, location, runner, action = QStringLiteral("list");
    QString source = QStringLiteral("winget");
    bool exact = false;
    bool force = false;
    bool interactive = false;
    bool all = false;
    bool acceptPackageAgreements = false;
    bool acceptSourceAgreements = false;
    int limit = 30;
};

static int cmdSearch(const Args &args) {
    QString query = args.query.trimmed();
    if (!args.id.isEmpty())
        query = query.isEmpty() ? args.id.trimmed() : (query + QLatin1Char(' ') + args.id.trimmed());
    if (query.isEmpty()) {
        err(QStringLiteral("Type a package name to search. Example: winget search 7zip"));
        return 1;
    }
    QJsonArray entries;
    try {
        entries = loadIndex(false, false);
    } catch (const AppError &e) {
        err(e.msg);
        return 2;
    }
    const QStringList words = splitWords(query.toLower());
    QList<QJsonObject> matches;
    for (const QJsonValue &v : entries) {
        if (!v.isObject()) continue;
        const QJsonObject entry = v.toObject();
        const QString pid = entryId(entry);
        const QString name = entryName(entry);
        QStringList hayParts{pid, name};
        const QJsonValue tagsV = entry.value(QStringLiteral("Tags"));
        if (tagsV.isArray()) {
            for (const QJsonValue &t : tagsV.toArray())
                hayParts.append(t.isString() ? t.toString() : t.toVariant().toString());
        } else if (tagsV.isString()) {
            hayParts.append(tagsV.toString());
        }
        const QString hay = hayParts.join(QLatin1Char(' ')).toLower();
        if (args.exact) {
            if (pid.toLower() != query.toLower() && name.toLower() != query.toLower()) continue;
        } else {
            bool allWords = true;
            for (const QString &w : words)
                if (!hay.contains(w)) { allWords = false; break; }
            if (!allWords) continue;
        }
        matches.append(entry);
    }
    if (matches.isEmpty()) {
        out(QStringLiteral("No packages found for \"%1\".").arg(query));
        out(QStringLiteral("Tip: use the exact package ID with: winget show <Publisher.Package>"));
        return 1;
    }
    const int limit = args.limit > 0 ? args.limit : 30;
    const QList<QJsonObject> shown = matches.mid(0, limit);
    int idW = QStringLiteral("Id").size();
    int nameW = QStringLiteral("Name").size();
    int verW = QStringLiteral("Version").size();
    for (const QJsonObject &e : shown) {
        idW = std::max(idW, entryId(e).size());
        nameW = std::max(nameW, entryName(e).size());
        verW = std::max(verW, entryVersion(e).size());
    }
    out(padRight(QStringLiteral("Name"), nameW) + QStringLiteral("  ") +
        padRight(QStringLiteral("Id"), idW) + QStringLiteral("  ") +
        padRight(QStringLiteral("Version"), verW) + QStringLiteral("  Source"));
    out(QString(nameW, QLatin1Char('-')) + QStringLiteral("  ") + QString(idW, QLatin1Char('-')) +
        QStringLiteral("  ") + QString(verW, QLatin1Char('-')) + QStringLiteral("  ------"));
    for (const QJsonObject &e : shown) {
        out(padRight(entryName(e).left(nameW), nameW) + QStringLiteral("  ") +
            padRight(entryId(e), idW) + QStringLiteral("  ") +
            padRight(entryVersion(e), verW) + QStringLiteral("  winget"));
    }
    if (matches.size() > limit) {
        out();
        out(QStringLiteral("Showing %1 of %2 results. Add more words or use --limit N.")
                .arg(limit).arg(matches.size()));
    }
    out();
    out(QStringLiteral("Install with: winget install --id <Id> --exact"));
    return 0;
}

static int cmdShow(const Args &args) {
    const QString packageId = !args.package.isEmpty() ? args.package : args.id;
    if (packageId.isEmpty()) {
        err(QStringLiteral("winget show needs a package id. Example: winget show --id 7zip.7zip"));
        return 1;
    }
    QString version;
    QVariantMap installer, meta, selected;
    try {
        resolveManifest(packageId, args.version, version, installer, meta);
        selected = selectInstaller(installer, args.scope);
    } catch (const AppError &e) {
        err(e.msg);
        return 2;
    }
    const QString pkgName = isTruthy(meta.value(QStringLiteral("PackageName")))
                                ? variantString(meta.value(QStringLiteral("PackageName"))) : packageId;
    out(QStringLiteral("Found %1 [%2]").arg(pkgName, packageId));
    const QString pkgVersion = isTruthy(meta.value(QStringLiteral("PackageVersion")))
                                   ? variantString(meta.value(QStringLiteral("PackageVersion"))) : version;
    out(QStringLiteral("Version: %1").arg(pkgVersion));
    for (const QString &key : {QStringLiteral("Publisher"), QStringLiteral("License"), QStringLiteral("HomepageUrl")}) {
        if (isTruthy(meta.value(key))) {
            const QString label = key == QLatin1String("HomepageUrl") ? QStringLiteral("Homepage") : key;
            out(QStringLiteral("%1: %2").arg(label, variantString(meta.value(key))));
        }
    }
    QString desc;
    if (isTruthy(meta.value(QStringLiteral("ShortDescription"))))
        desc = variantString(meta.value(QStringLiteral("ShortDescription")));
    else if (isTruthy(meta.value(QStringLiteral("Description"))))
        desc = variantString(meta.value(QStringLiteral("Description")));
    if (!desc.isEmpty()) {
        desc = desc.trimmed();
        desc.replace(QLatin1Char('\n'), QLatin1Char(' '));
        out(QStringLiteral("Description: %1").arg(desc));
    }
    QString itype = variantString(selected.value(QStringLiteral("InstallerType")));
    if (itype.isEmpty()) itype = variantString(installer.value(QStringLiteral("InstallerType")));
    if (itype.isEmpty()) itype = QStringLiteral("exe");
    QString arch = variantString(selected.value(QStringLiteral("Architecture")));
    if (arch.isEmpty()) arch = QStringLiteral("neutral");
    out(QStringLiteral("Installer: %1 (%2)").arg(itype, arch));
    out(QStringLiteral("Installer URL: %1").arg(variantString(selected.value(QStringLiteral("InstallerUrl")))));
    if (isTruthy(selected.value(QStringLiteral("InstallerSha256"))))
        out(QStringLiteral("SHA-256: %1").arg(variantString(selected.value(QStringLiteral("InstallerSha256")))));
    out(QStringLiteral("Source: winget (%1)").arg(REPO));
    out(QStringLiteral("Install with: winget install --id %1 --exact").arg(packageId));
    return 0;
}

static QString urlFileName(const QString &url) {
    QString s = url;
    const int scheme = s.indexOf(QLatin1String("://"));
    if (scheme >= 0) {
        const int pathStart = s.indexOf(QLatin1Char('/'), scheme + 3);
        s = pathStart >= 0 ? s.mid(pathStart) : QString();
    }
    const int cut = s.indexOf(QRegularExpression(QStringLiteral("[?#]")));
    if (cut >= 0) s = s.left(cut);
    const int slash = s.lastIndexOf(QLatin1Char('/'));
    const QString name = slash >= 0 ? s.mid(slash + 1) : s;
    return QUrl::fromPercentEncoding(name.toUtf8());
}

static int cmdInstall(const Args &args, bool upgrading) {
    const QString query = !args.package.isEmpty() ? args.package : args.id;
    if (query.isEmpty()) {
        err(QStringLiteral("winget install needs a package ID. Example: winget install --id Git.Git --exact"));
        return 1;
    }
    QString packageId = query;
    QString version;
    QVariantMap installer, meta, selected;
    try {
        QJsonObject entry;
        if (findIndexEntry(query, entry)) {
            packageId = entryId(entry);
        } else if (args.id.isEmpty() && !query.contains(QLatin1Char('.'))) {
            const QJsonArray entries = loadIndex(false, true);
            const QStringList words = splitWords(query.toLower());
            QList<QJsonObject> scored;
            for (const QJsonValue &v : entries) {
                if (!v.isObject()) continue;
                const QJsonObject e = v.toObject();
                const QString hay = (entryId(e) + QLatin1Char(' ') + entryName(e)).toLower();
                bool allWords = true;
                for (const QString &w : words)
                    if (!hay.contains(w)) { allWords = false; break; }
                if (allWords) scored.append(e);
            }
            if (scored.isEmpty()) {
                err(QStringLiteral("No package named %1 found. Try: winget search %2").arg(reprQuote(query), query));
                return 1;
            }
            if (scored.size() > 1 && !args.exact) {
                out(QStringLiteral("Several packages match %1:").arg(reprQuote(query)));
                for (int i = 0; i < scored.size() && i < 10; ++i)
                    out(QStringLiteral("  %1  %2  %3").arg(entryId(scored.at(i)), entryName(scored.at(i)),
                                                            entryVersion(scored.at(i))));
                out(QStringLiteral("Use the full ID: winget install --id <Id> --exact"));
                return 1;
            }
            packageId = entryId(scored.first());
        }
        resolveManifest(packageId, args.version, version, installer, meta);
        selected = selectInstaller(installer, args.scope);
    } catch (const AppError &e) {
        err(e.msg);
        return 2;
    }

    QJsonObject state = loadState();
    const bool hasPrevious = state.contains(packageId) && state.value(packageId).isObject();
    const QJsonObject previous = hasPrevious ? state.value(packageId).toObject() : QJsonObject();
    if (hasPrevious && !args.force && !upgrading && args.version.isEmpty()) {
        if (jsonString(previous, QStringLiteral("version")) == version) {
            const QString pkgName = isTruthy(meta.value(QStringLiteral("PackageName")))
                                        ? variantString(meta.value(QStringLiteral("PackageName"))) : packageId;
            out(QStringLiteral("%1 [%2] version %3 is already installed.").arg(pkgName, packageId, version));
            out(QStringLiteral("Use --force to reinstall it, or 'winget uninstall --id %1'.").arg(packageId));
            return 0;
        }
    }
    if (hasPrevious && upgrading && !args.force) {
        const QString prevVer = jsonString(previous, QStringLiteral("version"));
        if (compareVersionKey(prevVer.isEmpty() ? QStringLiteral("0") : prevVer, version) >= 0) {
            out(QStringLiteral("%1 is already up to date (%2).").arg(packageId, prevVer));
            return 0;
        }
    }

    const QString runner = !args.runner.isEmpty() ? args.runner : runnerDefault();
    try {
        checkRunner();
    } catch (const AppError &e) {
        err(e.msg);
        return 2;
    }

    const QString url = variantString(selected.value(QStringLiteral("InstallerUrl")));
    QString expected = variantString(selected.value(QStringLiteral("InstallerSha256"))).trimmed().toLower();
    static const QRegularExpression shaRe(QStringLiteral("^[0-9a-f]{64}$"));
    if (!shaRe.match(expected).hasMatch()) {
        err(QStringLiteral("The manifest has no valid SHA-256 checksum. Refusing to download it."));
        return 2;
    }
    QString filename = urlFileName(url);
    if (filename.isEmpty()) filename = packageId + QStringLiteral(".exe");
    filename.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9._+-]")), QStringLiteral("_"));
    QDir().mkpath(cacheDir());
    const QString downloadDir = cacheDir() + QStringLiteral("/downloads");
    QDir().mkpath(downloadDir);
    const QString dest = downloadDir + QLatin1Char('/') + expected.left(16) + QLatin1Char('-') + filename;

    const QString name = isTruthy(meta.value(QStringLiteral("PackageName")))
                             ? variantString(meta.value(QStringLiteral("PackageName"))) : packageId;
    out(QStringLiteral("Found %1 [%2] version %3").arg(name, packageId, version));
    out(QStringLiteral("Source: winget (%1)").arg(REPO));
    out(QStringLiteral("Runner: %1").arg(runner == QLatin1String("compat")
                                             ? QStringLiteral("sabyOS Compatibility Layer") : QStringLiteral("Wine 11")));
    if (QFileInfo(dest).isFile() && sha256File(dest) == expected) {
        out(QStringLiteral("Using cached download (checksum OK)."));
    } else {
        out(QStringLiteral("Downloading %1 ...").arg(url));
        const QString tmp = dest + QStringLiteral(".part");
        try {
            httpGetToFile(url, tmp, 300);
        } catch (const AppError &e) {
            QFile::remove(tmp);
            err(QStringLiteral("Download failed: %1").arg(e.msg));
            return 1;
        }
        const QString actual = sha256File(tmp);
        if (actual != expected) {
            QFile::remove(tmp);
            err(QStringLiteral("Checksum mismatch for %1.\nExpected: %2\nGot:      %3")
                    .arg(filename, expected, actual.isEmpty() ? QStringLiteral("(unreadable)") : actual));
            return 1;
        }
        if (QFile::exists(dest)) QFile::remove(dest);
        QFile::rename(tmp, dest);
        out(QStringLiteral("Checksum OK."));
    }

    QString itype = variantString(selected.value(QStringLiteral("InstallerType")));
    if (itype.isEmpty()) itype = variantString(installer.value(QStringLiteral("InstallerType")));
    if (itype.isEmpty()) itype = QStringLiteral("exe");
    itype = itype.toLower();
    QString sw;
    const bool hasSw = silentArgs(selected, sw);
    const bool interactive = args.interactive;
    QStringList wineArgs;
    auto appendSwitches = [&](const QString &defaults) {
        const QStringList parts = hasSw ? splitArgs(sw) : splitArgs(defaults);
        wineArgs += parts;
    };
    if (itype == QLatin1String("msi")) {
        wineArgs << QStringLiteral("msiexec") << QStringLiteral("/i") << dest;
        if (!interactive) appendSwitches(QStringLiteral("/qn /norestart"));
    } else if (itype == QLatin1String("inno")) {
        wineArgs << dest;
        if (!interactive) appendSwitches(QStringLiteral("/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP-"));
    } else if (itype == QLatin1String("nullsoft")) {
        wineArgs << dest;
        if (!interactive) appendSwitches(QStringLiteral("/S"));
    } else if (itype == QLatin1String("wix") || itype == QLatin1String("burn")) {
        wineArgs << dest;
        if (!interactive) appendSwitches(QStringLiteral("/quiet /norestart"));
    } else {
        wineArgs << dest;
        if (!interactive) appendSwitches(QStringLiteral("/S"));
    }
    if (!args.location.isEmpty() && itype == QLatin1String("nullsoft"))
        wineArgs << (QStringLiteral("/D=") + args.location);
    out(QStringLiteral("Installing %1 with %2...").arg(name, runner == QLatin1String("compat")
                                                                   ? QStringLiteral("sabyOS Compatibility Layer")
                                                                   : QStringLiteral("Wine 11")));
    if (runner == QLatin1String("compat") && !interactive) {
        out(QStringLiteral("Tip: if the installer has no silent option, run the downloaded file from"));
        out(QStringLiteral("      Settings > Windows apps, or use: winget install --id %1 --interactive").arg(packageId));
    }
    int code = 0;
    try {
        const ProcResult proc = runWine(runner, wineArgs, false, 0);
        code = proc.code;
    } catch (const AppError &e) {
        err(QStringLiteral("Could not start the installer with Wine: %1").arg(e.msg));
        return 1;
    }
    if (code != 0 && code != 1641 && code != 3010) {
        if (!interactive) {
            err(QStringLiteral("The installer returned code %1. Some installers need interactive mode.").arg(code));
            err(QStringLiteral("Try: winget install --id %1 --interactive").arg(packageId));
        } else {
            err(QStringLiteral("The installer returned code %1.").arg(code));
        }
        return 1;
    }
    QString selectedScope = variantString(selected.value(QStringLiteral("Scope")));
    QJsonObject entryObj;
    entryObj.insert(QStringLiteral("id"), packageId);
    entryObj.insert(QStringLiteral("name"), name);
    entryObj.insert(QStringLiteral("version"), version);
    entryObj.insert(QStringLiteral("publisher"), isTruthy(meta.value(QStringLiteral("Publisher")))
                                                   ? variantString(meta.value(QStringLiteral("Publisher")))
                                                   : QString());
    entryObj.insert(QStringLiteral("installer_type"), itype);
    entryObj.insert(QStringLiteral("installer_file"), dest);
    entryObj.insert(QStringLiteral("runner"), runner);
    entryObj.insert(QStringLiteral("scope"), !args.scope.isEmpty() ? args.scope
                                              : (!selectedScope.isEmpty() ? selectedScope : QStringLiteral("user")));
    entryObj.insert(QStringLiteral("installed_at"),
                    QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss")));
    try {
        const QList<QVariantMap> entries = queryUninstallEntries(runner);
        const QString lowered = name.toLower();
        for (const QVariantMap &item : entries) {
            const QString display = variantString(item.value(QStringLiteral("DisplayName"))).toLower();
            if (!lowered.isEmpty() && (display.contains(lowered) || lowered.contains(display))) {
                entryObj.insert(QStringLiteral("uninstall_string"),
                                variantString(item.value(QStringLiteral("UninstallString"))));
                break;
            }
        }
    } catch (...) {
    }
    state.insert(packageId, entryObj);
    saveState(state);
    out(QStringLiteral("%1 [%2] version %3 is installed.").arg(name, packageId, version));
    out(QStringLiteral("Run it from the Start menu, or use: winget list"));
    return 0;
}

static int cmdList(const Args &) {
    const QJsonObject state = loadState();
    if (state.isEmpty()) {
        out(QStringLiteral("No Windows apps installed by winget yet."));
        return 0;
    }
    QHash<QString, QJsonObject> entries;
    try {
        for (const QJsonValue &v : loadIndex(false, true))
            if (v.isObject()) {
                const QJsonObject o = v.toObject();
                entries.insert(entryId(o).toLower(), o);
            }
    } catch (const AppError &) {
    }
    const QStringList keys = state.keys();
    int nameW = QStringLiteral("Name").size();
    int idW = QStringLiteral("Id").size();
    int verW = QStringLiteral("Version").size();
    for (const QString &k : keys) {
        const QJsonObject item = state.value(k).toObject();
        QString nm = jsonString(item, QStringLiteral("name"));
        if (nm.isEmpty()) nm = k;
        QString id = jsonString(item, QStringLiteral("id"));
        if (id.isEmpty()) id = k;
        nameW = std::max(nameW, nm.size());
        idW = std::max(idW, id.size());
        verW = std::max(verW, jsonString(item, QStringLiteral("version")).size());
    }
    QStringList sorted = keys;
    std::sort(sorted.begin(), sorted.end(), [&state](const QString &a, const QString &b) {
        QString an = jsonString(state.value(a).toObject(), QStringLiteral("name"));
        if (an.isEmpty()) an = a;
        QString bn = jsonString(state.value(b).toObject(), QStringLiteral("name"));
        if (bn.isEmpty()) bn = b;
        return an.toLower() < bn.toLower();
    });
    out(padRight(QStringLiteral("Name"), nameW) + QStringLiteral("  ") +
        padRight(QStringLiteral("Id"), idW) + QStringLiteral("  ") +
        padRight(QStringLiteral("Version"), verW) + QStringLiteral("  ") +
        padRight(QStringLiteral("Available"), 10) + QStringLiteral("  Source"));
    for (const QString &key : sorted) {
        const QJsonObject item = state.value(key).toObject();
        QString nm = jsonString(item, QStringLiteral("name"));
        if (nm.isEmpty()) nm = key;
        QString id = jsonString(item, QStringLiteral("id"));
        if (id.isEmpty()) id = key;
        const QString ver = jsonString(item, QStringLiteral("version"));
        QString latest;
        const auto it = entries.constFind(id.toLower());
        if (it != entries.constEnd()) {
            const QString ev = entryVersion(it.value());
            if (compareVersionKey(ev, ver.isEmpty() ? QStringLiteral("0") : ver) > 0) latest = ev;
        }
        out(padRight(nm.left(nameW), nameW) + QStringLiteral("  ") + padRight(id, idW) +
            QStringLiteral("  ") + padRight(ver, verW) + QStringLiteral("  ") +
            padRight(latest.isEmpty() ? QStringLiteral("-") : latest, 10) + QStringLiteral("  winget"));
    }
    return 0;
}

static int cmdUpgrade(const Args &args) {
    const QJsonObject state = loadState();
    if (state.isEmpty()) {
        out(QStringLiteral("No Windows apps installed by winget. Nothing to upgrade."));
        return 0;
    }
    QHash<QString, QJsonObject> entries;
    try {
        for (const QJsonValue &v : loadIndex(false, true))
            if (v.isObject()) {
                const QJsonObject o = v.toObject();
                entries.insert(entryId(o).toLower(), o);
            }
    } catch (const AppError &e) {
        err(e.msg);
        return 2;
    }
    struct Upgrade { QString pid, oldVer, newVer; };
    QList<Upgrade> upgrades;
    for (const QString &key : state.keys()) {
        const QJsonObject item = state.value(key).toObject();
        QString pid = jsonString(item, QStringLiteral("id"));
        if (pid.isEmpty()) pid = key;
        const auto it = entries.constFind(pid.toLower());
        if (it == entries.constEnd()) continue;
        const QString oldVer = jsonString(item, QStringLiteral("version"));
        const QString newVer = entryVersion(it.value());
        if (compareVersionKey(newVer, oldVer.isEmpty() ? QStringLiteral("0") : oldVer) > 0)
            upgrades.append({pid, oldVer.isEmpty() ? QStringLiteral("?") : oldVer, newVer});
    }
    if (upgrades.isEmpty()) {
        out(QStringLiteral("All winget apps are up to date."));
        return 0;
    }
    if (!args.all && args.id.isEmpty()) {
        out(QStringLiteral("Name / Id / Installed version / Available version"));
        for (const Upgrade &u : upgrades)
            out(QStringLiteral("  %1  %2 -> %3").arg(u.pid, u.oldVer, u.newVer));
        out();
        out(QStringLiteral("Upgrade all with: winget upgrade --all"));
        return 0;
    }
    QList<Upgrade> targets = upgrades;
    if (!args.id.isEmpty()) {
        targets.clear();
        for (const Upgrade &u : upgrades)
            if (u.pid.toLower() == args.id.toLower()) targets.append(u);
        if (targets.isEmpty()) {
            out(QStringLiteral("%1 is already up to date.").arg(args.id));
            return 0;
        }
    }
    int rc = 0;
    for (const Upgrade &u : targets) {
        out();
        out(QStringLiteral("Upgrading %1 from %2 to %3...").arg(u.pid, u.oldVer, u.newVer));
        Args sub;
        sub.id = u.pid;
        sub.scope = args.scope;
        sub.runner = args.runner;
        sub.interactive = args.interactive;
        sub.exact = true;
        sub.acceptPackageAgreements = true;
        sub.acceptSourceAgreements = true;
        const int code = cmdInstall(sub, true);
        if (code != 0) rc = code;
    }
    return rc;
}

static int cmdUninstall(const Args &args) {
    const QString query = !args.package.isEmpty() ? args.package : args.id;
    if (query.isEmpty()) {
        err(QStringLiteral("winget uninstall needs a package id. Example: winget uninstall --id 7zip.7zip"));
        return 1;
    }
    QJsonObject state = loadState();
    QString key;
    const QString qLower = query.toLower();
    for (const QString &k : state.keys()) {
        const QJsonObject item = state.value(k).toObject();
        const QString id = jsonString(item, QStringLiteral("id"));
        const QString nm = jsonString(item, QStringLiteral("name"));
        if (k.toLower() == qLower || id.toLower() == qLower || nm.toLower() == qLower) {
            key = k;
            break;
        }
    }
    if (key.isEmpty()) {
        err(QStringLiteral("%1 is not listed in the winget installed apps. Run 'winget list'.").arg(query));
        return 1;
    }
    QJsonObject item = state.value(key).toObject();
    QString runner = args.runner;
    if (runner.isEmpty()) runner = jsonString(item, QStringLiteral("runner"));
    if (runner.isEmpty()) runner = runnerDefault();
    QString name = jsonString(item, QStringLiteral("name"));
    if (name.isEmpty()) name = key;
    QString uninstall = jsonString(item, QStringLiteral("uninstall_string"));
    if (uninstall.isEmpty()) {
        try {
            const QString nameLower = name.toLower();
            for (const QVariantMap &e : queryUninstallEntries(runner)) {
                const QString display = variantString(e.value(QStringLiteral("DisplayName"))).toLower();
                if (!display.isEmpty() && (display.contains(nameLower) || nameLower.contains(display))) {
                    uninstall = variantString(e.value(QStringLiteral("UninstallString")));
                    if (!uninstall.isEmpty()) break;
                }
            }
        } catch (...) {
        }
    }
    if (uninstall.isEmpty()) {
        err(QStringLiteral("Could not find the Windows uninstall command for %1.").arg(name));
        err(QStringLiteral("You can remove it with: sabyos-win-runner --runner %1 -- uninstaller").arg(runner));
        return 1;
    }
    QString cmdline = uninstall.trimmed();
    if (cmdline.startsWith(QLatin1Char('"')) && cmdline.endsWith(QLatin1Char('"')) &&
        cmdline.count(QLatin1Char('"')) == 2)
        cmdline = cmdline.mid(1, cmdline.size() - 2);
    if (!QRegularExpression(QStringLiteral("\\s/[Ss]\\b")).match(cmdline).hasMatch())
        cmdline += QStringLiteral(" /S");
    out(QStringLiteral("Uninstalling %1...").arg(name));
    int code = 0;
    try {
        code = runWine(runner, {QStringLiteral("cmd"), QStringLiteral("/c"), cmdline}, false, 0).code;
    } catch (const AppError &e) {
        err(QStringLiteral("Uninstall failed: %1").arg(e.msg));
        return 1;
    }
    if (code != 0 && code != 1605 && code != 1641 && code != 3010)
        err(QStringLiteral("The uninstaller returned code %1. Removing the app from the winget list anyway.").arg(code));
    state.remove(key);
    saveState(state);
    out(QStringLiteral("%1 is removed.").arg(name));
    return 0;
}

static int cmdSource(const Args &args) {
    const QString action = args.action.toLower();
    if (action == QLatin1String("list") || action == QLatin1String("ls")) {
        out(QStringLiteral("Name    Type    Argument"));
        out(QStringLiteral("------  ------  --------"));
        out(QStringLiteral("winget  Git     %1").arg(REPO));
        out();
        out(QStringLiteral("The winget source is the official Microsoft winget-pkgs repository."));
        out(QStringLiteral("Search index: svrooij/winget-pkgs-index (daily copy of winget-pkgs)."));
        out(QStringLiteral("Installers are downloaded from the official manifest URLs."));
        return 0;
    }
    if (action == QLatin1String("update") || action == QLatin1String("refresh")) {
        try {
            const QJsonArray entries = loadIndex(true, false);
            out(QStringLiteral("winget source updated: %1 packages.").arg(entries.size()));
        } catch (const AppError &e) {
            err(e.msg);
            return 2;
        }
        return 0;
    }
    err(QStringLiteral("winget source: use 'list' or 'update'."));
    return 1;
}

static int cmdInfo() {
    out(QStringLiteral("winget %1 (sabyOS)").arg(VERSION));
    out(QStringLiteral("Source: winget -> %1").arg(REPO));
    QString configured;
    QFile f(QStringLiteral("/etc/sabyos/windows-runner"));
    if (f.open(QIODevice::ReadOnly)) configured = QString::fromUtf8(f.readAll()).trimmed();
    else configured = runnerDefault();
    out(QStringLiteral("Default runner: %1 (%2)").arg(configured,
        configured == QLatin1String("compat") ? QStringLiteral("sabyOS Compatibility Layer") : QStringLiteral("Wine 11")));
    out(QStringLiteral("Wine: %1").arg(wineFound() ? QStringLiteral("found") : QStringLiteral("not installed")));
    out(QStringLiteral("Install folder: %1").arg(QFileInfo(stateFile()).absolutePath()));
    return 0;
}

// ---------------------------------------------------------------------------
// Command line
// ---------------------------------------------------------------------------
static QString mainHelp() {
    return QStringLiteral(
        "usage: winget [-h] [--version] [--info] {search,find,show,info,install,add,list,ls,upgrade,update,uninstall,remove,rm,source} ...\n"
        "\n"
        "Install Windows apps from the official Microsoft winget repository on sabyOS.\n"
        "\n"
        "positional arguments:\n"
        "  {search,find,show,info,install,add,list,ls,upgrade,update,uninstall,remove,rm,source}\n"
        "    search (find)        search the winget repository\n"
        "    show (info)          show package details\n"
        "    install (add)        download and install a package\n"
        "    list (ls)            list installed Windows apps\n"
        "    upgrade (update)     list or install upgrades\n"
        "    uninstall (remove, rm)\n"
        "                         uninstall a Windows app\n"
        "    source               manage winget sources\n"
        "\n"
        "options:\n"
        "  -h, --help            show this help message and exit\n"
        "  --version             show program's version number and exit\n"
        "  --info                show winget and Wine information");
}

static QString commandHelp(const QString &cmd) {
    if (cmd == QLatin1String("search"))
        return QStringLiteral("usage: winget search [-h] [-e] [--id ID] [--source SOURCE] [--limit LIMIT] [query]\n\nSearch the winget repository.");
    if (cmd == QLatin1String("show"))
        return QStringLiteral("usage: winget show [-h] [--id ID] [-v VERSION] [--scope SCOPE] [--source SOURCE] [package]\n\nShow package details.");
    if (cmd == QLatin1String("install"))
        return QStringLiteral("usage: winget install [-h] [--id ID] [-v VERSION] [-e] [--scope {user,machine}] [--location LOCATION]\n"
                              "                      [--runner {wine,compat}] [--force] [--interactive] [--source SOURCE] [package]\n\nDownload and install a package.");
    if (cmd == QLatin1String("list"))
        return QStringLiteral("usage: winget list [-h] [--source SOURCE]\n\nList installed Windows apps.");
    if (cmd == QLatin1String("upgrade"))
        return QStringLiteral("usage: winget upgrade [-h] [--id ID] [--all] [--scope {user,machine}] [--runner {wine,compat}] [--interactive] [package]\n\nList or install upgrades.");
    if (cmd == QLatin1String("uninstall"))
        return QStringLiteral("usage: winget uninstall [-h] [--id ID] [--runner {wine,compat}] [--source SOURCE] [package]\n\nUninstall a Windows app.");
    if (cmd == QLatin1String("source"))
        return QStringLiteral("usage: winget source [-h] [action]\n\nManage winget sources.");
    return QString();
}

static QString normalizeCommand(const QString &c) {
    if (c == QLatin1String("find")) return QStringLiteral("search");
    if (c == QLatin1String("info")) return QStringLiteral("show");
    if (c == QLatin1String("add")) return QStringLiteral("install");
    if (c == QLatin1String("ls")) return QStringLiteral("list");
    if (c == QLatin1String("update")) return QStringLiteral("upgrade");
    if (c == QLatin1String("remove") || c == QLatin1String("rm")) return QStringLiteral("uninstall");
    return c;
}

static bool isKnownCommand(const QString &c) {
    return c == QLatin1String("search") || c == QLatin1String("show") || c == QLatin1String("install") ||
           c == QLatin1String("list") || c == QLatin1String("upgrade") || c == QLatin1String("uninstall") ||
           c == QLatin1String("source");
}

struct ParseOutcome {
    int exitCode = 0;
    bool run = true;
};

static int argError(const QString &msg) {
    err(QStringLiteral("winget: error: %1").arg(msg));
    return 2;
}

static ParseOutcome parseSubArgs(const QString &cmd, const QStringList &tokens, Args &a) {
    static const QSet<QString> commandsWithId = {QStringLiteral("search"), QStringLiteral("show"),
                                                 QStringLiteral("install"), QStringLiteral("upgrade"),
                                                 QStringLiteral("uninstall")};
    QSet<QString> allowed;
    if (cmd == QLatin1String("search"))
        allowed = {QStringLiteral("-e"), QStringLiteral("--exact"), QStringLiteral("--id"),
                   QStringLiteral("--source"), QStringLiteral("--limit")};
    else if (cmd == QLatin1String("show"))
        allowed = {QStringLiteral("-v"), QStringLiteral("--version"), QStringLiteral("--id"),
                   QStringLiteral("--scope"), QStringLiteral("--source")};
    else if (cmd == QLatin1String("install"))
        allowed = {QStringLiteral("--id"), QStringLiteral("-v"), QStringLiteral("--version"),
                   QStringLiteral("-e"), QStringLiteral("--exact"), QStringLiteral("--scope"),
                   QStringLiteral("--location"), QStringLiteral("--runner"), QStringLiteral("--force"),
                   QStringLiteral("--interactive"), QStringLiteral("--silent"),
                   QStringLiteral("--accept-package-agreements"), QStringLiteral("--accept-source-agreements"),
                   QStringLiteral("--disable-interactivity"), QStringLiteral("--source")};
    else if (cmd == QLatin1String("list"))
        allowed = {QStringLiteral("--source")};
    else if (cmd == QLatin1String("upgrade"))
        allowed = {QStringLiteral("--id"), QStringLiteral("--all"), QStringLiteral("--scope"),
                   QStringLiteral("--runner"), QStringLiteral("--interactive"),
                   QStringLiteral("--accept-package-agreements"), QStringLiteral("--accept-source-agreements")};
    else if (cmd == QLatin1String("uninstall"))
        allowed = {QStringLiteral("--id"), QStringLiteral("--runner"), QStringLiteral("--source")};
    else if (cmd == QLatin1String("source"))
        allowed = {};

    QString positional;
    bool havePositional = false;
    bool endOptions = false;
    for (int i = 0; i < tokens.size(); ++i) {
        QString tok = tokens.at(i);
        if (!endOptions && tok == QLatin1String("--")) { endOptions = true; continue; }
        if (!endOptions && (tok == QLatin1String("-h") || tok == QLatin1String("--help"))) {
            out(commandHelp(cmd));
            return {0, false};
        }
        QString name = tok, value;
        bool hasValue = false;
        if (!endOptions && tok.startsWith(QLatin1String("--")) && tok.contains(QLatin1Char('='))) {
            const int eq = tok.indexOf(QLatin1Char('='));
            name = tok.left(eq);
            value = tok.mid(eq + 1);
            hasValue = true;
        }
        if (!endOptions && name.startsWith(QLatin1Char('-')) && name != QLatin1String("-")) {
            if (!allowed.contains(name) || name == QLatin1String("-h")) {
                if (name.startsWith(QLatin1String("--")) && (name == QLatin1String("--help"))) {
                    out(commandHelp(cmd));
                    return {0, false};
                }
                return {argError(QStringLiteral("unrecognized arguments: %1").arg(tok)), false};
            }
            auto needValue = [&]() -> bool {
                if (hasValue) return true;
                if (i + 1 >= tokens.size())
                    return false;
                value = tokens.at(++i);
                hasValue = true;
                return true;
            };
            auto setValueOpt = [&](QString &target) -> ParseOutcome {
                if (!needValue())
                    return {argError(QStringLiteral("argument %1: expected one argument").arg(name)), false};
                target = value;
                return {0, true};
            };
            ParseOutcome po;
            if (name == QLatin1String("-e") || name == QLatin1String("--exact")) {
                if (hasValue) return {argError(QStringLiteral("argument %1: ignored explicit argument '%2'").arg(name, value)), false};
                a.exact = true;
            } else if (name == QLatin1String("--id")) {
                po = setValueOpt(a.id);
                if (!po.run) return po;
            } else if (name == QLatin1String("-v") || name == QLatin1String("--version")) {
                if (cmd != QLatin1String("show") && cmd != QLatin1String("install")) {
                    return {argError(QStringLiteral("unrecognized arguments: %1").arg(tok)), false};
                }
                po = setValueOpt(a.version);
                if (!po.run) return po;
            } else if (name == QLatin1String("--scope")) {
                po = setValueOpt(a.scope);
                if (!po.run) return po;
                if ((cmd == QLatin1String("install") || cmd == QLatin1String("upgrade")) &&
                    a.scope != QLatin1String("user") && a.scope != QLatin1String("machine"))
                    return {argError(QStringLiteral("argument --scope: invalid choice: '%1' (choose from 'user', 'machine')").arg(a.scope)), false};
            } else if (name == QLatin1String("--source")) {
                po = setValueOpt(a.source);
                if (!po.run) return po;
            } else if (name == QLatin1String("--limit")) {
                QString limitText;
                po = setValueOpt(limitText);
                if (!po.run) return po;
                bool ok = false;
                const int n = value.toInt(&ok);
                if (!ok) return {argError(QStringLiteral("argument --limit: invalid int value: '%1'").arg(value)), false};
                a.limit = n;
            } else if (name == QLatin1String("--location")) {
                po = setValueOpt(a.location);
                if (!po.run) return po;
            } else if (name == QLatin1String("--runner")) {
                po = setValueOpt(a.runner);
                if (!po.run) return po;
                if (a.runner != QLatin1String("wine") && a.runner != QLatin1String("compat"))
                    return {argError(QStringLiteral("argument --runner: invalid choice: '%1' (choose from 'wine', 'compat')").arg(a.runner)), false};
            } else if (name == QLatin1String("--force")) {
                if (hasValue) return {argError(QStringLiteral("argument --force: ignored explicit argument '%1'").arg(value)), false};
                a.force = true;
            } else if (name == QLatin1String("--interactive") || name == QLatin1String("--silent")) {
                if (hasValue) return {argError(QStringLiteral("argument %1: ignored explicit argument '%2'").arg(name, value)), false};
                a.interactive = true;
            } else if (name == QLatin1String("--all")) {
                if (hasValue) return {argError(QStringLiteral("argument --all: ignored explicit argument '%1'").arg(value)), false};
                a.all = true;
            } else if (name == QLatin1String("--accept-package-agreements")) {
                if (hasValue) return {argError(QStringLiteral("argument %1: ignored explicit argument '%2'").arg(name, value)), false};
                a.acceptPackageAgreements = true;
            } else if (name == QLatin1String("--accept-source-agreements")) {
                if (hasValue) return {argError(QStringLiteral("argument %1: ignored explicit argument '%2'").arg(name, value)), false};
                a.acceptSourceAgreements = true;
            } else if (name == QLatin1String("--disable-interactivity")) {
                if (hasValue) return {argError(QStringLiteral("argument %1: ignored explicit argument '%2'").arg(name, value)), false};
            }
            continue;
        }
        // positional
        bool takesPositional = commandsWithId.contains(cmd) || cmd == QLatin1String("source");
        if (!takesPositional)
            return {argError(QStringLiteral("unrecognized arguments: %1").arg(tok)), false};
        if (havePositional)
            return {argError(QStringLiteral("unrecognized arguments: %1").arg(tok)), false};
        positional = tok;
        havePositional = true;
        if (cmd == QLatin1String("source")) a.action = tok;
        else if (cmd == QLatin1String("search")) a.query = tok;
        else a.package = tok;
    }
    return {0, true};
}

int main(int argc, char **argv) {
    std::signal(SIGPIPE, SIG_IGN);
    QStringList raw;
    for (int i = 1; i < argc; ++i) raw.append(QString::fromLocal8Bit(argv[i]));
    Args args;
    int i = 0;
    bool wantHelp = false;
    while (i < raw.size()) {
        const QString tok = raw.at(i);
        if (tok == QLatin1String("-h") || tok == QLatin1String("--help")) { wantHelp = true; ++i; break; }
        if (tok == QLatin1String("--version")) {
            out(QStringLiteral("winget %1 (sabyOS)").arg(VERSION));
            return 0;
        }
        if (tok == QLatin1String("--info")) { args.info = true; ++i; continue; }
        if (tok.startsWith(QLatin1Char('-'))) {
            return argError(QStringLiteral("unrecognized arguments: %1").arg(tok));
        }
        const QString cmd = normalizeCommand(tok);
        if (!isKnownCommand(cmd)) {
            return argError(QStringLiteral("argument command: invalid choice: '%1' (choose from 'search', 'show', 'install', 'list', 'upgrade', 'uninstall', 'source')").arg(tok));
        }
        args.command = cmd;
        ++i;
        break;
    }
    if (wantHelp) {
        out(mainHelp());
        return 0;
    }
    if (i < raw.size() && !args.command.isEmpty()) {
        const ParseOutcome po = parseSubArgs(args.command, raw.mid(i), args);
        if (!po.run) return po.exitCode;
    } else if (i < raw.size() && args.command.isEmpty()) {
        // --info followed by a command
        const QString tok = raw.at(i);
        const QString cmd = normalizeCommand(tok);
        if (isKnownCommand(cmd)) {
            args.command = cmd;
            const ParseOutcome po = parseSubArgs(cmd, raw.mid(i + 1), args);
            if (!po.run) return po.exitCode;
        } else {
            return argError(QStringLiteral("argument command: invalid choice: '%1' (choose from 'search', 'show', 'install', 'list', 'upgrade', 'uninstall', 'source')").arg(tok));
        }
    }
    if (args.info) return cmdInfo();
    if (args.command.isEmpty()) {
        out(mainHelp());
        return 0;
    }
    try {
        if (args.command == QLatin1String("search")) return cmdSearch(args);
        if (args.command == QLatin1String("show")) return cmdShow(args);
        if (args.command == QLatin1String("install")) return cmdInstall(args, false);
        if (args.command == QLatin1String("list")) return cmdList(args);
        if (args.command == QLatin1String("upgrade")) return cmdUpgrade(args);
        if (args.command == QLatin1String("uninstall")) return cmdUninstall(args);
        if (args.command == QLatin1String("source")) return cmdSource(args);
    } catch (const AppError &e) {
        err(e.msg);
        return 2;
    }
    out(mainHelp());
    return 0;
}
