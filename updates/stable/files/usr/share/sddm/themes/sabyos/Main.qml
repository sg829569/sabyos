/*
 * sabyOS 1.6.0 SDDM login theme
 * Palette-aware: every color and image comes from theme.conf (Saby Green or
 * Dex Pink). Missing keys fall back to the Saby Green look.
 */
import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: root

    function cfg(key, fallback) {
        if (typeof config !== "undefined" && config[key] !== undefined && config[key] !== "")
            return String(config[key]);
        return fallback;
    }

    // Palette (theme.conf keys)
    readonly property string pColor: cfg("color", "#050A08")
    readonly property string pAccent: cfg("accent", "#2BE879")
    readonly property string pAccentHover: cfg("accentHover", "#37E983")
    readonly property string pAccentText: cfg("accentText", "#04110B")
    readonly property string pTextBright: cfg("textBright", "#F0FCF5")
    readonly property string pTextSoft: cfg("textSoft", "#B8D6C5")
    readonly property string pTextDim: cfg("textDim", "#79A48E")
    readonly property string pTextSub: cfg("textSub", "#7FC9A2")
    readonly property string pPlaceholder: cfg("placeholder", "#6F9884")
    readonly property string pPanel: cfg("panel", "#E60D1A14")
    readonly property string pPanelBorder: cfg("panelBorder", "#2A4D3B")
    readonly property string pPanelHover: cfg("panelHover", "#163528")
    readonly property string pBorder: cfg("border", "#2A4D3B")
    readonly property string pSessionBg: cfg("sessionBg", "#B30B1711")
    readonly property string pSessionBorder: cfg("sessionBorder", "#213E30")
    readonly property string pSessionHover: cfg("sessionHover", "#163528")
    readonly property string pSessionText: cfg("sessionText", "#B9D9C8")
    readonly property string pMenuBg: cfg("menuBg", "#0F2119")
    readonly property string pMenuBorder: cfg("menuBorder", "#254836")
    readonly property string pMenuSelected: cfg("menuSelected", "#1F5A3D")
    readonly property string pButtonBg: cfg("buttonBg", "#0F2119")
    readonly property string pButtonHover: cfg("buttonHover", "#17382A")
    readonly property string pButtonText: cfg("buttonText", "#D8EFE2")
    readonly property string pBadgeBg: cfg("badgeBg", "#1B3D2D")
    readonly property string pBadgeText: cfg("badgeText", "#7CF2AE")
    readonly property string pLiveText: cfg("liveText", "#7CF2AE")
    readonly property string pError: cfg("error", "#FF6B7A")
    readonly property string pErrorText: cfg("errorText", "#FF8A97")
    readonly property string pVeil1: cfg("veil1", "#66030A06")
    readonly property string pVeil2: cfg("veil2", "#33030A06")
    readonly property string pVeil3: cfg("veil3", "#99030A06")
    readonly property string pFooter: cfg("footer", "#6F9B85")
    readonly property string pFooterLeft: cfg("footerLeft", "#A6CDB8")
    readonly property string pTagline: cfg("tagline", "VERSION 1.6.0  \u00b7  GREEN BLOOM")
    readonly property string pFooterText: cfg("footer", "Debian 12 base  \u00b7  Dark Green Edition")

    // Follow the real X11 screen size. The old fixed 1920x1080 size clipped
    // the login screen on small VMware displays and low resolution monitors.
    width: Screen.width > 0 ? Screen.width : 1280
    height: Screen.height > 0 ? Screen.height : 720
    color: pColor

    property string currentUser: (typeof userModel !== "undefined" && userModel.lastUser) ? userModel.lastUser : ""
    // Local selected session. Do not depend on sessionModel.lastIndex: it is
    // read-only in SDDM, so writing it broke the desktop menu before login.
    // Hotfix 47: KDE Plasma is the default when it is in the desktop list,
    // also when SDDM saved LXDE in state.conf. A click on the desktop menu
    // still selects LXDE for this login.
    property int sessionIndex: 0
    property bool sessionChosen: false
    property string errorText: ""
    property bool sessionMenuOpen: false

    function plasmaIndex() {
        for (var i = 0; i < sessionLabels.count; i++) {
            var it = sessionLabels.itemAt(i);
            if (it && /(^|\/)plasma\.desktop$/.test(String(it.file || "")))
                return i;
        }
        return -1;
    }

    function preferredSessionIndex() {
        var pi = plasmaIndex();
        if (pi >= 0)
            return pi;
        if (typeof sessionModel !== "undefined" && sessionModel.lastIndex >= 0)
            return sessionModel.lastIndex;
        return 0;
    }

    Component.onCompleted: {
        sessionIndex = preferredSessionIndex();
        if (userField.text.length > 0)
            passwordField.forceActiveFocus();
        else
            userField.forceActiveFocus();
    }

    function sessionLabel(index) {
        if (typeof sessionModel === "undefined" || sessionLabels.count === 0)
            return "KDE Plasma (X11)";
        var pos = Math.max(0, Math.min(index, sessionLabels.count - 1));
        var item = sessionLabels.itemAt(pos);
        return (item && item.label) ? item.label : "KDE Plasma (X11)";
    }

    Repeater {
        id: sessionLabels
        model: typeof sessionModel !== "undefined" ? sessionModel : 0
        delegate: Item {
            visible: false
            property string label: model.name
            property string file: model.file || ""
        }
    }

    // SDDM 0.19 (Debian 12) has no sessionModel.count property; SDDM 0.21
    // added it. Use the Repeater count when the model has no count, so the
    // desktop menu works and the chosen desktop is passed to sddm.login().
    function sessionCount() {
        if (typeof sessionModel !== "undefined" && sessionModel.count !== undefined)
            return sessionModel.count;
        return sessionLabels.count;
    }

    function chooseSession(index) {
        if (index < 0 || index >= root.sessionCount())
            return;
        root.sessionIndex = index;
        root.sessionChosen = true;
        root.sessionMenuOpen = false;
    }

    function tryLogin() {
        errorText = "";
        var username = userField.text.trim();
        if (username === "") {
            errorText = "Enter your user name.";
            userField.forceActiveFocus();
            return;
        }
        if (!root.sessionChosen)
            root.sessionIndex = root.preferredSessionIndex();
        var idx = root.sessionIndex;
        if (idx < 0 || idx >= root.sessionCount())
            idx = 0;
        if (typeof sddm !== "undefined") {
            sddm.login(username, passwordField.text, idx);
        }
    }

    function loginFailed() {
        errorText = "Wrong password. Try again.";
        passwordField.text = "";
        passwordField.forceActiveFocus();
    }

    Image {
        id: wallpaper
        anchors.fill: parent
        source: root.cfg("background", "background.png")
        fillMode: Image.PreserveAspectCrop
        asynchronous: false
    }

    // Dark veil keeps the login card readable over the wallpaper.
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: root.pVeil1 }
            GradientStop { position: 0.45; color: root.pVeil2 }
            GradientStop { position: 1.0; color: root.pVeil3 }
        }
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width * 0.9, 430)
        spacing: 10

        Image {
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: 128
            Layout.preferredHeight: 128
            source: root.cfg("logo", "logo.png")
            sourceSize.width: 256
            sourceSize.height: 256
            smooth: true
        }

        Text {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 8
            text: "sabyOS"
            color: root.pTextBright
            font.family: "Ubuntu"
            font.pixelSize: 46
            font.weight: Font.Bold
            font.letterSpacing: 2
        }

        Text {
            Layout.alignment: Qt.AlignHCenter
            Layout.bottomMargin: 26
            text: root.pTagline
            color: root.pTextSub
            font.family: "Ubuntu"
            font.pixelSize: 12
            font.letterSpacing: 3
        }

        // User + password glass card
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 58
            radius: 0
            color: root.pPanel
            border.width: 1
            border.color: root.errorText !== "" ? root.pError : (passwordField.activeFocus ? root.pAccent : root.pBorder)

            Behavior on border.color { ColorAnimation { duration: 150 } }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 10
                spacing: 12

                Rectangle {
                    Layout.preferredWidth: 30
                    Layout.preferredHeight: 30
                    radius: 0
                    color: root.pBadgeBg
                    Text {
                        anchors.centerIn: parent
                        text: "S"
                        color: root.pBadgeText
                        font.family: "Ubuntu"
                        font.pixelSize: 15
                        font.weight: Font.Bold
                    }
                }

                TextInput {
                    id: userField
                    Layout.preferredWidth: 112
                    Layout.maximumWidth: 132
                    Layout.fillHeight: true
                    verticalAlignment: TextInput.AlignVCenter
                    text: root.currentUser
                    color: root.pTextSoft
                    selectionColor: root.pAccent
                    selectedTextColor: root.pAccentText
                    font.family: "Ubuntu"
                    font.pixelSize: 15
                    clip: true
                    selectByMouse: true
                    KeyNavigation.tab: passwordField
                    Keys.onReturnPressed: passwordField.forceActiveFocus()
                    Keys.onEnterPressed: passwordField.forceActiveFocus()

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "User"
                        color: root.pPlaceholder
                        font.family: "Ubuntu"
                        font.pixelSize: 15
                        visible: userField.text.length === 0
                    }
                }

                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 40

                    TextInput {
                        id: passwordField
                        anchors.fill: parent
                        verticalAlignment: TextInput.AlignVCenter
                        echoMode: TextInput.Password
                        passwordCharacter: "\u25cf"
                        color: root.pTextBright
                        selectionColor: root.pAccent
                        selectedTextColor: root.pAccentText
                        font.family: "Ubuntu"
                        font.pixelSize: 15
                        clip: true
                        focus: true
                        KeyNavigation.backtab: userField

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "Password"
                            color: root.pPlaceholder
                            font.family: "Ubuntu"
                            font.pixelSize: 15
                            visible: passwordField.text.length === 0
                        }

                        Keys.onReturnPressed: root.tryLogin()
                        Keys.onEnterPressed: root.tryLogin()
                    }
                }

                Rectangle {
                    Layout.preferredWidth: 38
                    Layout.preferredHeight: 38
                    radius: 0
                    color: loginMouse.containsMouse ? root.pAccentHover : root.pAccent

                    Text {
                        anchors.centerIn: parent
                        text: "\u2192"
                        color: root.pAccentText
                        font.family: "Ubuntu"
                        font.pixelSize: 21
                        font.weight: Font.Bold
                    }

                    MouseArea {
                        id: loginMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.tryLogin()
                    }
                }
            }
        }

        Text {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 6
            text: root.errorText !== "" ? root.errorText : "Press Enter to sign in"
            color: root.errorText !== "" ? root.pErrorText : root.pTextDim
            font.family: "Ubuntu"
            font.pixelSize: 13
        }

        Text {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 2
            visible: typeof config !== "undefined" && String(config.liveHint) === "1"
            text: "Live session password: poyo_tesing404"
            color: root.pLiveText
            font.family: "Ubuntu"
            font.pixelSize: 13
            font.weight: Font.DemiBold
        }

        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 22
            Layout.preferredWidth: 300
            Layout.preferredHeight: 38
            radius: 0
            color: sessionMouse.containsMouse ? root.pSessionHover : root.pSessionBg
            border.width: 1
            border.color: root.sessionMenuOpen ? root.pAccent : root.pSessionBorder

            Text {
                anchors.centerIn: parent
                text: "Desktop: " + root.sessionLabel(root.sessionIndex) + (root.sessionCount() > 1 ? "  \u25be" : "")
                color: root.pSessionText
                font.family: "Ubuntu"
                font.pixelSize: 13
            }
            MouseArea {
                id: sessionMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.sessionMenuOpen = !root.sessionMenuOpen
            }
        }

        Text {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 0
            visible: root.sessionCount() > 1
            text: "Click the desktop name to change the desktop"
            color: root.pPlaceholder
            font.family: "Ubuntu"
            font.pixelSize: 11
        }

        Column {
            Layout.alignment: Qt.AlignHCenter
            spacing: 6
            visible: root.sessionMenuOpen && root.sessionCount() > 1
            Repeater {
                model: typeof sessionModel !== "undefined" ? sessionModel : 0
                delegate: Rectangle {
                    width: 300
                    height: 34
                    radius: 0
                    color: index === root.sessionIndex ? root.pMenuSelected : root.pMenuBg
                    border.width: 1
                    border.color: index === root.sessionIndex ? root.pAccent : root.pMenuBorder
                    Text {
                        anchors.centerIn: parent
                        text: model.name
                        color: root.pTextBright
                        font.family: "Ubuntu"
                        font.pixelSize: 13
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: root.chooseSession(index)
                    }
                }
            }
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 10
            spacing: 14

            Rectangle {
                Layout.preferredWidth: 132
                Layout.preferredHeight: 40
                radius: 0
                color: rebootMouse.containsMouse ? root.pButtonHover : root.pButtonBg
                border.width: 1
                border.color: root.pMenuBorder

                Text {
                    anchors.centerIn: parent
                    text: "Restart"
                    color: root.pButtonText
                    font.family: "Ubuntu"
                    font.pixelSize: 13
                }
                MouseArea {
                    id: rebootMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof sddm !== "undefined") sddm.reboot();
                    }
                }
            }

            Rectangle {
                Layout.preferredWidth: 132
                Layout.preferredHeight: 40
                radius: 0
                color: powerMouse.containsMouse ? root.pButtonHover : root.pButtonBg
                border.width: 1
                border.color: root.pMenuBorder

                Text {
                    anchors.centerIn: parent
                    text: "Shut down"
                    color: root.pButtonText
                    font.family: "Ubuntu"
                    font.pixelSize: 13
                }
                MouseArea {
                    id: powerMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (typeof sddm !== "undefined") sddm.powerOff();
                    }
                }
            }
        }
    }

    Text {
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: 34
        text: "sabyOS 1.6.0"
        color: root.pFooterLeft
        font.family: "Ubuntu"
        font.pixelSize: 14
        font.weight: Font.DemiBold
    }

    Text {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 34
        text: root.pFooterText
        color: root.pFooter
        font.family: "Ubuntu"
        font.pixelSize: 13
    }

    Connections {
        target: typeof sddm !== "undefined" ? sddm : null
        function onLoginFailed() { root.loginFailed(); }
        function onLoginSucceeded() { root.errorText = ""; }
    }

}
