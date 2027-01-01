// sabyOS winver - C++ / Qt5 Widgets (no Python)
//
// A Windows 11 style "About" dialog for sabyOS. It copies the winver
// layout and text format (product name, version and OS build, copyright,
// OK button), with sharp square edges and the active Saby Green / Dex Pink
// theme. No Microsoft code, logo or other assets are used.
//
// Usage:
//   winver                 open the dialog (print text when there is no display)
//   winver --text          print the version details
//   winver --version       print the version and OS build
//   winver --screenshot FILE [--theme saby-green|dex-pink]
//   winver --help
//
// Build: see build.sh in this folder.
#include <QtWidgets>
#include <QtGui>
#include <QtCore>

#include <cstdio>

static const QString FALLBACK_VERSION = QStringLiteral("1.6.0.63");
static const QString FALLBACK_BASE = QStringLiteral("Debian 12 (bookworm)");
static const QString FALLBACK_CODENAME = QStringLiteral("Green Bloom");

// ---------------------------------------------------------------------------
// Theme palette (same values as sabyos-settings)
// ---------------------------------------------------------------------------

struct Theme {
    QString id;
    QString name;
    QString iconTheme;
    QHash<QString, QString> c;

    static QString root() {
        return QString::fromLocal8Bit(qgetenv("SABYOS_ROOT")).trimmed();
    }

    static QString normalize(QString value) {
        value = value.trimmed().toLower().replace('_', '-');
        if (value == "dex-pink" || value == "pink" || value == "dexpink" || value == "dex")
            return "dex-pink";
        return "saby-green";
    }

    static QHash<QString, QString> green() {
        return {
            {"bg", "#07110c"}, {"side_bg", "#050d09"}, {"card_bg", "#0c1a13"},
            {"card_title", "#d9ffe9"}, {"item_selected_text", "#f4fff9"},
            {"card_border", "#1e4030"}, {"border_soft", "#28513c"},
            {"field_bg", "#0e1e16"}, {"accent", "#2be879"}, {"accent_hover", "#54f294"},
            {"accent_text", "#04110b"}, {"text", "#e8f6ee"}, {"text_bright", "#f2fff8"},
            {"text_sub", "#b9e6cf"}, {"text_muted", "#94bfa8"}, {"text_disabled", "#5d7c6b"},
            {"good", "#7cf2ae"}, {"warn", "#ffd27a"},
            {"button_bg", "#10241a"}, {"button_hover", "#173b2a"},
            {"item_hover", "#0f2118"}, {"item_selected", "#174a33"},
            {"log_bg", "#050d09"}, {"log_text", "#c8efd9"}, {"scroll", "#2a5942"},
        };
    }

    static QHash<QString, QString> pink() {
        return {
            {"bg", "#2a0a1f"}, {"side_bg", "#200815"}, {"card_bg", "#3a1028"},
            {"card_title", "#ffd3ea"}, {"item_selected_text", "#fff0f8"},
            {"card_border", "#6b2550"}, {"border_soft", "#7e2f5f"},
            {"field_bg", "#320d23"}, {"accent", "#ff529e"}, {"accent_hover", "#ff78b6"},
            {"accent_text", "#2a0a1f"}, {"text", "#ffe0f2"}, {"text_bright", "#fff0f8"},
            {"text_sub", "#f5bbd8"}, {"text_muted", "#d69bbb"}, {"text_disabled", "#8f6480"},
            {"good", "#ff9ccb"}, {"warn", "#ffd27a"},
            {"button_bg", "#451433"}, {"button_hover", "#5a1b42"},
            {"item_hover", "#4a1634"}, {"item_selected", "#6b1b4a"},
            {"log_bg", "#200815"}, {"log_text", "#ffd6ea"}, {"scroll", "#7a2f5a"},
        };
    }

    static Theme load() {
        Theme t;
        QString state = QString::fromLocal8Bit(qgetenv("SABYOS_THEME")).trimmed();
        if (state.isEmpty()) {
            QFile f(root() + "/etc/sabyos/theme");
            if (f.open(QIODevice::ReadOnly | QIODevice::Text))
                state = QString::fromUtf8(f.readAll()).trimmed();
        }
        t.id = normalize(state);
        if (t.id == "dex-pink") {
            t.name = "Dex Pink";
            t.iconTheme = "DexPink";
            t.c = pink();
        } else {
            t.name = "Saby Green";
            t.iconTheme = "SabyGreen";
            t.c = green();
        }
        return t;
    }

    QString qss(QString tpl) const {
        static const QRegularExpression rx("@([a-z_0-9]+)");
        QRegularExpressionMatchIterator it = rx.globalMatch(tpl);
        QVector<QRegularExpressionMatch> matches;
        while (it.hasNext()) matches.append(it.next());
        for (int i = matches.size() - 1; i >= 0; --i) {
            const auto &m = matches.at(i);
            const QString token = m.captured(1);
            if (c.contains(token))
                tpl.replace(m.capturedStart(), m.capturedLength(), c.value(token));
        }
        return tpl;
    }
};

static Theme gTheme;

// Sharp square corners, like the sabyOS desktop and the Windows 11 winver box.
static const char *STYLE = R"QSS(
* { font-family: "Ubuntu", "DejaVu Sans", sans-serif; font-size: 10pt; }
QDialog, QWidget#root { background: @bg; }
QLabel#product { font-size: 22pt; font-weight: 700; color: @text_bright; }
QLabel#version { font-size: 10.5pt; color: @text_sub; }
QLabel#copyright { font-size: 9pt; color: @text_muted; }
QLabel#logoText { font-size: 30pt; font-weight: 700; color: @accent; }
QFrame#card {
    background: @card_bg; border: 1px solid @card_border; border-radius: 0px;
}
QLabel#detailKey { font-size: 9.5pt; color: @text_muted; }
QLabel#detailValue { font-size: 9.5pt; color: @text; }
QPushButton {
    background: @button_bg; color: @text; border: 1px solid @border_soft;
    border-radius: 0px; padding: 7px 20px;
}
QPushButton:hover { background: @button_hover; border-color: @accent; }
QPushButton#primary {
    background: @accent; color: @accent_text; border: 1px solid @accent;
    font-weight: 600;
}
QPushButton#primary:hover { background: @accent_hover; }
)QSS";

// ---------------------------------------------------------------------------
// OS information
// ---------------------------------------------------------------------------

struct OsInfo {
    QString version;
    QString base;
    QString codename;
};

static QString rootPath(const QString &path) { return Theme::root() + path; }

static QString readText(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) return QString();
    return QString::fromUtf8(f.readAll());
}

static QString releaseValue(const QString &line) {
    QString s = line.section('=', 1).trimmed();
    if (s.size() >= 2 &&
        ((s.startsWith(QLatin1Char('"')) && s.endsWith(QLatin1Char('"'))) ||
         (s.startsWith(QLatin1Char('\'')) && s.endsWith(QLatin1Char('\'')))))
        s = s.mid(1, s.size() - 2);
    return s;
}

static OsInfo loadOsInfo() {
    OsInfo info;
    info.version = FALLBACK_VERSION;
    info.base = FALLBACK_BASE;
    info.codename = FALLBACK_CODENAME;
    for (const QString &raw : readText(rootPath("/etc/sabyos-release")).split('\n')) {
        const QString s = raw.trimmed();
        if (s.startsWith("SABYOS_VERSION=")) {
            const QString v = releaseValue(s);
            if (!v.isEmpty()) info.version = v;
        } else if (s.startsWith("SABYOS_BASE=")) {
            const QString v = releaseValue(s);
            if (!v.isEmpty()) info.base = v;
        } else if (s.startsWith("SABYOS_CODENAME=")) {
            const QString v = releaseValue(s);
            if (!v.isEmpty()) info.codename = v;
        }
    }
    return info;
}

static QString productVersion(const QString &version) {
    QStringList parts = version.split('.', Qt::SkipEmptyParts);
    if (parts.size() > 3) parts = parts.mid(0, 3);
    return parts.isEmpty() ? version : parts.join('.');
}

static QString versionLine(const OsInfo &info) {
    return QStringLiteral("Version %1 (OS build %2)").arg(info.codename, info.version);
}

static QString kernelLine() {
    const QString type = QSysInfo::kernelType();
    const QString ver = QSysInfo::kernelVersion();
    if (type.compare("linux", Qt::CaseInsensitive) == 0) return "Linux " + ver;
    if (type.isEmpty()) return ver;
    return type + " " + ver;
}

static QString desktopName() {
    const QString d = QString::fromLocal8Bit(qgetenv("XDG_CURRENT_DESKTOP")).trimmed();
    return d.isEmpty() ? QStringLiteral("KDE Plasma / LXDE") : d;
}

static QString copyrightLine() {
    return QString::fromUtf8("\xC2\xA9 2026 sabyOS contributors. All rights reserved.");
}

static QString versionText(const OsInfo &info, const QString &themeName) {
    QStringList lines;
    lines << QStringLiteral("sabyOS ") + productVersion(info.version);
    lines << versionLine(info);
    lines << copyrightLine();
    lines << QString();
    lines << QStringLiteral("Base: ") + info.base;
    lines << QStringLiteral("Kernel: ") + kernelLine();
    lines << QStringLiteral("Desktop: ") + desktopName();
    lines << QStringLiteral("Theme: ") + themeName;
    return lines.join('\n') + '\n';
}

static QIcon appIcon() {
    const QString themeDir = gTheme.id == "dex-pink" ? QStringLiteral("dex-pink")
                                                     : QStringLiteral("saby-green");
    const QStringList paths = {
        rootPath("/usr/share/icons/" + gTheme.iconTheme + "/256x256/apps/sabyos.png"),
        rootPath("/usr/share/icons/hicolor/256x256/apps/sabyos.png"),
        rootPath("/usr/share/sabyos/themes/" + themeDir + "/app-icons/128x128/apps/sabyos.png"),
    };
    for (const QString &p : paths) {
        if (QFile::exists(p)) return QIcon(p);
    }
    return QIcon::fromTheme("sabyos");
}

// ---------------------------------------------------------------------------
// Dialog
// ---------------------------------------------------------------------------

class WinverDialog : public QDialog {
public:
    explicit WinverDialog(const OsInfo &info, QWidget *parent = nullptr) : QDialog(parent) {
        setWindowTitle("About sabyOS");
        setFixedSize(470, 340);
        setWindowIcon(appIcon());
        setStyleSheet(gTheme.qss(QString::fromLatin1(STYLE)));

        auto *root = new QWidget(this);
        root->setObjectName("root");
        auto *outer = new QVBoxLayout(this);
        outer->setContentsMargins(0, 0, 0, 0);
        outer->addWidget(root);

        auto *lay = new QVBoxLayout(root);
        lay->setContentsMargins(26, 22, 26, 20);
        lay->setSpacing(0);

        auto *top = new QHBoxLayout();
        top->setSpacing(16);
        auto *logo = new QLabel();
        logo->setFixedSize(64, 64);
        logo->setAlignment(Qt::AlignCenter);
        const QPixmap pm = appIcon().pixmap(64, 64);
        if (!pm.isNull()) {
            logo->setPixmap(pm);
        } else {
            logo->setText("S");
            logo->setObjectName("logoText");
        }
        top->addWidget(logo, 0, Qt::AlignTop);

        auto *titles = new QVBoxLayout();
        titles->setSpacing(4);
        auto *product = new QLabel(QStringLiteral("sabyOS ") + productVersion(info.version));
        product->setObjectName("product");
        product->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto *version = new QLabel(versionLine(info));
        version->setObjectName("version");
        version->setTextInteractionFlags(Qt::TextSelectableByMouse);
        titles->addWidget(product);
        titles->addWidget(version);
        titles->addStretch(1);
        top->addLayout(titles, 1);
        lay->addLayout(top);

        lay->addSpacing(10);
        auto *copyright = new QLabel(copyrightLine());
        copyright->setObjectName("copyright");
        lay->addWidget(copyright);

        lay->addSpacing(14);
        auto *card = new QFrame();
        card->setObjectName("card");
        auto *grid = new QGridLayout(card);
        grid->setContentsMargins(14, 10, 14, 10);
        grid->setHorizontalSpacing(18);
        grid->setVerticalSpacing(6);
        addRow(grid, 0, "Base", info.base);
        addRow(grid, 1, "Kernel", kernelLine());
        addRow(grid, 2, "Desktop", desktopName());
        addRow(grid, 3, "Theme", gTheme.name + " (" + gTheme.id + ")");
        grid->setColumnStretch(1, 1);
        lay->addWidget(card);

        lay->addStretch(1);
        auto *bottom = new QHBoxLayout();
        bottom->addStretch(1);
        auto *ok = new QPushButton("OK");
        ok->setObjectName("primary");
        ok->setDefault(true);
        ok->setFixedWidth(92);
        bottom->addWidget(ok);
        lay->addLayout(bottom);

        connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    }

private:
    static void addRow(QGridLayout *grid, int row, const QString &key, const QString &value) {
        auto *k = new QLabel(key);
        k->setObjectName("detailKey");
        auto *v = new QLabel(value);
        v->setObjectName("detailValue");
        v->setTextInteractionFlags(Qt::TextSelectableByMouse);
        grid->addWidget(k, row, 0, Qt::AlignLeft | Qt::AlignVCenter);
        grid->addWidget(v, row, 1, Qt::AlignLeft | Qt::AlignVCenter);
    }
};

static const char *USAGE =
    "sabyOS winver - show the sabyOS version like Windows 11 winver.\n"
    "\n"
    "Usage: winver [OPTION]\n"
    "  (no option)        Open the About sabyOS window (prints text if no display)\n"
    "  --text, -t         Print the version details in the terminal\n"
    "  --version, -v      Print the version and OS build\n"
    "  --screenshot FILE  Save the dialog as an image (offscreen render)\n"
    "  --theme ID         Use saby-green or dex-pink for the dialog or screenshot\n"
    "  --help, -h         Show this help\n";

int main(int argc, char **argv) {
    QStringList args;
    for (int i = 1; i < argc; ++i) args.append(QString::fromLocal8Bit(argv[i]));

    const bool help = args.contains("--help") || args.contains("-h");
    const bool textOnly = args.contains("--text") || args.contains("-t");
    const bool versionOnly = args.contains("--version") || args.contains("-v");
    const int shotIdx = args.indexOf("--screenshot");
    const bool shot = shotIdx >= 0;
    QString shotFile = QStringLiteral("/tmp/sabyos-winver.png");
    if (shot && shotIdx + 1 < args.size()) shotFile = args.at(shotIdx + 1);
    const int themeIdx = args.indexOf("--theme");
    if (themeIdx >= 0 && themeIdx + 1 < args.size())
        qputenv("SABYOS_THEME", args.at(themeIdx + 1).toLocal8Bit());

    gTheme = Theme::load();
    const OsInfo info = loadOsInfo();

    if (help) {
        std::fputs(USAGE, stdout);
        return 0;
    }
    if (versionOnly) {
        QTextStream out(stdout);
        out << "sabyOS " << productVersion(info.version)
            << " (OS build " << info.version << ")\n";
        return 0;
    }
    if (textOnly) {
        QTextStream out(stdout);
        out << versionText(info, gTheme.name);
        return 0;
    }

    const bool haveDisplay = !qgetenv("DISPLAY").isEmpty() ||
                             !qgetenv("WAYLAND_DISPLAY").isEmpty() ||
                             !qgetenv("QT_QPA_PLATFORM").isEmpty();
    if (!shot && !haveDisplay) {
        QTextStream out(stdout);
        out << versionText(info, gTheme.name);
        return 0;
    }
    if (shot && !haveDisplay) qputenv("QT_QPA_PLATFORM", "offscreen");

    QApplication app(argc, argv);
    QIcon::setThemeName(gTheme.iconTheme);
    app.setApplicationName("sabyOS winver");
    app.setFont(QFont("Ubuntu", 10));
    WinverDialog dlg(info);
    dlg.show();
    if (shot) {
        QTimer::singleShot(900, &app, [&dlg, &app, shotFile]() {
            dlg.grab().save(shotFile);
            app.quit();
        });
    }
    return app.exec();
}
