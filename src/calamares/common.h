// Shared helpers for the sabyOS Calamares C++ job modules.
// No Python: these are Qt/C++ plugins loaded by Calamares (interface qtplugin).
#ifndef SABYOS_CALAMARES_COMMON_H
#define SABYOS_CALAMARES_COMMON_H

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

#include <glob.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>

#include "CppJob.h"
#include "GlobalStorage.h"
#include "Job.h"
#include "JobQueue.h"
#include "utils/CalamaresUtilsSystem.h"
#include "utils/Logger.h"

namespace SabyosCalamares
{

inline QString sysRootPath(const QString &root, const QString &rel)
{
    QString base = root;
    while (base.size() > 1 && base.endsWith(QLatin1Char('/')))
        base.chop(1);
    QString r = rel;
    while (r.startsWith(QLatin1Char('/')))
        r.remove(0, 1);
    if (base.isEmpty())
        base = QStringLiteral("/");
    return base == QLatin1String("/") ? QLatin1Char('/') + r : base + QLatin1Char('/') + r;
}

inline bool readTextFile(const QString &path, QString &out)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    out = QString::fromUtf8(f.readAll());
    return true;
}

inline QString readText(const QString &path)
{
    QString text;
    readTextFile(path, text);
    return text;
}

inline bool writeTextFile(const QString &root, const QString &rel, const QString &text, int mode = -1)
{
    const QString path = sysRootPath(root, rel);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    const QByteArray data = text.toUtf8();
    const bool ok = f.write(data) == data.size();
    f.close();
    if (mode >= 0 && ok) {
        QFile::Permissions p;
        if (mode & 0400) p |= QFileDevice::ReadOwner;
        if (mode & 0200) p |= QFileDevice::WriteOwner;
        if (mode & 0100) p |= QFileDevice::ExeOwner;
        if (mode & 0040) p |= QFileDevice::ReadGroup;
        if (mode & 0020) p |= QFileDevice::WriteGroup;
        if (mode & 0010) p |= QFileDevice::ExeGroup;
        if (mode & 0004) p |= QFileDevice::ReadOther;
        if (mode & 0002) p |= QFileDevice::WriteOther;
        if (mode & 0001) p |= QFileDevice::ExeOther;
        QFile::setPermissions(path, p);
    }
    return ok;
}

inline void removePath(const QString &root, const QString &rel)
{
    const QString path = sysRootPath(root, rel);
    QFileInfo fi(path);
    if (!fi.exists() && !fi.isSymLink())
        return;
    if (fi.isDir() && !fi.isSymLink())
        QDir(path).removeRecursively();
    else
        QFile::remove(path);
}

inline void removeGlob(const QString &root, const QString &pattern)
{
    const QString full = sysRootPath(root, pattern);
    glob_t g;
    memset(&g, 0, sizeof(g));
    if (::glob(full.toLocal8Bit().constData(), 0, nullptr, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; ++i) {
            const QString path = QString::fromLocal8Bit(g.gl_pathv[i]);
            QFileInfo fi(path);
            if (fi.isDir() && !fi.isSymLink())
                QDir(path).removeRecursively();
            else
                QFile::remove(path);
        }
        ::globfree(&g);
    }
}

inline QVariantMap variantMap(const QVariant &v)
{
    if (v.type() == QVariant::Map)
        return v.toMap();
    if (v.type() == QVariant::Hash) {
        QVariantMap m;
        const QVariantHash h = v.toHash();
        for (auto it = h.constBegin(); it != h.constEnd(); ++it)
            m.insert(it.key(), it.value());
        return m;
    }
    return QVariantMap();
}

inline QStringList stringList(const QVariant &v)
{
    QStringList out;
    if (v.type() == QVariant::StringList) {
        out = v.toStringList();
    } else if (v.type() == QVariant::List) {
        for (const QVariant &item : v.toList()) {
            if (item.type() == QVariant::String)
                out.append(item.toString());
        }
    } else if (v.type() == QVariant::String) {
        if (!v.toString().isEmpty())
            out.append(v.toString());
    }
    return out;
}

// Run a command on the host and merge stdout/stderr, like Python's
// subprocess.run(capture_output=True, text=True, stderr=STDOUT).
inline QPair<int, QString> runHost(const QStringList &args, int timeoutSec = 60)
{
    if (args.isEmpty())
        return qMakePair(127, QStringLiteral("missing command"));
    QProcess proc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    proc.setProcessEnvironment(env);
    proc.setProgram(args.first());
    proc.setArguments(args.mid(1));
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.setStandardInputFile(QProcess::nullDevice());
    proc.start();
    if (!proc.waitForStarted(5000))
        return qMakePair(127, proc.errorString());
    if (!proc.waitForFinished(timeoutSec <= 0 ? -1 : timeoutSec * 1000)) {
        proc.kill();
        proc.waitForFinished(2000);
        return qMakePair(124, QStringLiteral("timeout after %1 seconds").arg(timeoutSec));
    }
    const QString out = QString::fromUtf8(proc.readAllStandardOutput());
    const int rc = proc.exitStatus() == QProcess::NormalExit ? proc.exitCode() : 127;
    return qMakePair(rc, out);
}

// Run a command inside the target system, through Calamares' System helper.
// If Calamares' System is not initialised (for example a plain unit test),
// run it on the host so the logic can still be tested.
inline int targetCall(const QStringList &args, int timeoutSec = 1800)
{
    auto *sys = CalamaresUtils::System::instance();
    if (sys)
        return sys->targetEnvCall(args, QString(), QString(),
                                  std::chrono::seconds(timeoutSec));
    return runHost(args, timeoutSec).first;
}

inline QString unameRelease()
{
    struct utsname uts;
    if (::uname(&uts) == 0)
        return QString::fromLocal8Bit(uts.release);
    return QString();
}

}  // namespace SabyosCalamares

#endif
