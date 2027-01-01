/*
 * sabyOS 1.6.0 desktop layout
 * A Windows 11 style desktop: a single full-width bottom panel with
 * centered Start + pinned/running apps, and a system tray + clock on the right.
 */
var panel = new Panel
var panelScreen = panel.screen

panel.location = "bottom"
panel.height = 48

// Left flexible spacer -> centers Start and the app icons.
var leftSpacer = panel.addWidget("org.kde.plasma.panelspacer")
leftSpacer.currentConfigGroup = ["Configuration", "General"]
leftSpacer.writeConfig("expanding", true)

// Start button (uses the sabyOS emblem).
var kickoff = panel.addWidget("org.kde.plasma.kickoff")
kickoff.currentConfigGroup = ["Shortcuts"]
kickoff.writeConfig("global", "Alt+F1")
kickoff.currentConfigGroup = ["Configuration", "General"]
kickoff.writeConfig("icon", "sabyos")
kickoff.writeConfig("favoritesPortedToKAstats", false)
kickoff.writeConfig("favoritesDisplay", 0)
kickoff.writeConfig("favorites", [
    "applications:firefox-developer-edition.desktop",
    "applications:firefox-private.desktop",
    "applications:sabyos-store.desktop",
    "applications:org.kde.dolphin.desktop",
    "applications:org.kde.konsole.desktop",
    "applications:systemsettings.desktop",
    "applications:sabyos-taskmanager.desktop",
    "applications:sabyos-update.desktop",
    "applications:sabyos-winboat.desktop",
    "applications:sabyos-windows-app.desktop",
    "applications:sabyos-welcome.desktop"
])

// Pinned + running apps (Windows 11 style icon-only task manager).
var tasks = panel.addWidget("org.kde.plasma.icontasks")
tasks.currentConfigGroup = ["Configuration", "General"]
tasks.writeConfig("launchers", [
    "applications:firefox-developer-edition.desktop",
    "applications:firefox-private.desktop",
    "applications:org.kde.dolphin.desktop",
    "applications:org.kde.konsole.desktop",
    "applications:sabyos-store.desktop",
    "applications:systemsettings.desktop",
    "applications:sabyos-taskmanager.desktop",
    "applications:sabyos-winboat.desktop",
    "applications:sabyos-windows-app.desktop",
    "applications:sabyos-settings.desktop"
])
tasks.writeConfig("showToolTips", true)
tasks.writeConfig("highlightWindows", true)
tasks.writeConfig("groupedTaskVisualization", 0)

// Right flexible spacer -> pushes the tray to the right edge.
var rightSpacer = panel.addWidget("org.kde.plasma.panelspacer")
rightSpacer.currentConfigGroup = ["Configuration", "General"]
rightSpacer.writeConfig("expanding", true)

// System tray and clock.
var tray = panel.addWidget("org.kde.plasma.systemtray")
tray.currentConfigGroup = ["Configuration", "General"]
tray.writeConfig("iconSpacing", 2)

var clock = panel.addWidget("org.kde.plasma.digitalclock")
clock.currentConfigGroup = ["Configuration", "Appearance"]
clock.writeConfig("showDate", true)
clock.writeConfig("dateFormat", "shortDate")
clock.writeConfig("use24hFormat", 2)
clock.writeConfig("fontFamily", "Ubuntu")
clock.writeConfig("boldText", false)
clock.currentConfigGroup = ["Configuration", "Configuration", "Appearance"]
clock.writeConfig("fontFamily", "Ubuntu")
clock.writeConfig("boldText", false)

// Wallpaper.
var desktopsArray = desktopsForActivity(currentActivity());
for (var j = 0; j < desktopsArray.length; j++) {
    desktopsArray[j].wallpaperPlugin = "org.kde.image";
    desktopsArray[j].currentConfigGroup = ["Wallpaper", "org.kde.image", "General"];
    desktopsArray[j].writeConfig("Image", "file:///usr/share/wallpapers/sabyOS/contents/images/3840x2160.png");
    desktopsArray[j].writeConfig("FillMode", 2);
}
