// sabyOS Calamares job: read the netinstall check-box choices for sabyOS.
// C++/Qt plugin, interface "qtplugin" (no Python).
#include "common.h"

using namespace Calamares;

namespace
{

class SabyosChoicesJob : public CppJob
{
public:
    explicit SabyosChoicesJob(QObject *parent = nullptr) : CppJob(parent) {}
    ~SabyosChoicesJob() override {}

    QString prettyName() const override
    {
        return QStringLiteral("sabyOS install choices");
    }

    JobResult exec() override
    {
        using namespace SabyosCalamares;
        QStringList packages;
        GlobalStorage *gs = JobQueue::instanceGlobalStorage();
        QVariant ops;
        if (gs) {
            ops = gs->value(QStringLiteral("packageOperations"));
            collectOperations(ops, packages);
        }

        // Also read the old packagechooser selection if it exists (compatibility).
        QString chosen;
        if (gs) {
            const QStringList keys = {QStringLiteral("packagechooser_packagechooser"),
                                      QStringLiteral("packagechooser_sabyos-components"),
                                      QStringLiteral("packagechooser")};
            for (const QString &key : keys) {
                const QVariant value = gs->value(key);
                if (!value.isValid() || value.isNull())
                    continue;
                QString text;
                if (value.type() == QVariant::String) {
                    text = value.toString();
                } else if (value.type() == QVariant::StringList) {
                    text = value.toStringList().join(QLatin1Char(','));
                } else if (value.type() == QVariant::List) {
                    QStringList parts;
                    for (const QVariant &item : value.toList())
                        parts.append(item.toString());
                    text = parts.join(QLatin1Char(','));
                }
                if (!text.isEmpty()) {
                    chosen = text;
                    break;
                }
            }
        }

        QStringList seen;
        for (const QString &item : packages) {
            if (!seen.contains(item))
                seen.append(item);
        }

        cDebug() << "sabyOS choices (packages):" << seen << "packagechooser:" << chosen;
        if (gs) {
            gs->insert(QStringLiteral("sabyos_choices_packages"), seen);
            gs->insert(QStringLiteral("sabyos_choices_packagechooser"), chosen);
            // Stop the packages module from installing these one by one.
            gs->insert(QStringLiteral("packageOperations"), QStringList());
        } else {
            cWarning() << "sabyOS choices: could not save choices: no global storage";
        }
        return JobResult::ok();
    }

private:
    static void collectOperations(const QVariant &value, QStringList &packages)
    {
        if (value.type() == QVariant::String) {
            const QString text = value.toString().trimmed();
            if (!text.isEmpty())
                packages.append(text);
            return;
        }
        if (value.type() == QVariant::Map || value.type() == QVariant::Hash) {
            const QVariantMap map = SabyosCalamares::variantMap(value);
            for (const QString &key : {QStringLiteral("package"), QStringLiteral("name")}) {
                const QVariant v = map.value(key);
                if (v.type() == QVariant::String && !v.toString().trimmed().isEmpty()) {
                    packages.append(v.toString().trimmed());
                    return;
                }
            }
            for (auto it = map.constBegin(); it != map.constEnd(); ++it)
                collectOperations(it.value(), packages);
            return;
        }
        if (value.type() == QVariant::List || value.type() == QVariant::StringList) {
            const QVariantList list = value.toList();
            for (const QVariant &item : list)
                collectOperations(item, packages);
        }
    }
};

}  // namespace

static const unsigned char qt_pluginMetaData[]
    __attribute__((section(".qtmetadata"), used)) = {
        0x51, 0x54, 0x4d, 0x45, 0x54, 0x41, 0x44, 0x41, 0x54, 0x41, 0x20, 0x21, 0x00, 0x05, 0x0f, 0x00,
        0xbf, 0x02, 0x78, 0x1a, 0x69, 0x6f, 0x2e, 0x63, 0x61, 0x6c, 0x61, 0x6d, 0x61, 0x72, 0x65, 0x73,
        0x2e, 0x50, 0x6c, 0x75, 0x67, 0x69, 0x6e, 0x46, 0x61, 0x63, 0x74, 0x6f, 0x72, 0x79, 0x03, 0x6d,
        0x5a, 0x66, 0x73, 0x4a, 0x6f, 0x62, 0x46, 0x61, 0x63, 0x74, 0x6f, 0x72, 0x79, 0xff};

extern "C" const char *qt_plugin_query_metadata()
{
    return reinterpret_cast<const char *>(qt_pluginMetaData);
}

extern "C" QObject *qt_plugin_instance()
{
    return new SabyosChoicesJob();
}
