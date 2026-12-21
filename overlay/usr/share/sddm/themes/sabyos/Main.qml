/*
 * sabyOS 1.6.0 SDDM login theme
 */
import QtQuick 2.15
import QtQuick.Window 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: root
    // Follow the real X11 screen size. The old fixed 1920x1080 size clipped
    // the login screen on small VMware displays and low resolution monitors.
    width: Screen.width > 0 ? Screen.width : 1280
    height: Screen.height > 0 ? Screen.height : 720
    color: "#050A08"

    property string currentUser: (typeof userModel !== "undefined" && userModel.lastUser) ? userModel.lastUser : ""
    // Local selected session. Do not depend on sessionModel.lastIndex: it is
    // read-only in SDDM, so writing it broke the desktop menu before login.
    property int sessionIndex: (typeof sessionModel !== "undefined" && sessionModel.lastIndex >= 0) ? sessionModel.lastIndex : 0
    property string errorText: ""
    property bool sessionMenuOpen: false

    Component.onCompleted: {
        if (typeof sessionModel !== "undefined" && sessionModel.lastIndex >= 0)
            sessionIndex = sessionModel.lastIndex;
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
        source: "background.png"
        fillMode: Image.PreserveAspectCrop
        asynchronous: false
    }

    // Light dark veil keeps the login card readable without hiding the
    // classic green background.
    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#66030A06" }
            GradientStop { position: 0.45; color: "#33030A06" }
            GradientStop { position: 1.0; color: "#99030A06" }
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
            source: "logo.png"
            sourceSize.width: 256
            sourceSize.height: 256
            smooth: true
        }

        Text {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 8
            text: "sabyOS"
            color: "#F0FCF5"
            font.family: "Ubuntu"
            font.pixelSize: 46
            font.weight: Font.Bold
            font.letterSpacing: 2
        }

        Text {
            Layout.alignment: Qt.AlignHCenter
            Layout.bottomMargin: 26
            text: "VERSION 1.6.0  ·  GREEN BLOOM"
            color: "#7FC9A2"
            font.family: "Ubuntu"
            font.pixelSize: 12
            font.letterSpacing: 3
        }

        // User + password glass card
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 58
            radius: 0
            color: "#E60D1A14"
            border.width: 1
            border.color: root.errorText !== "" ? "#FF6B7A" : (passwordField.activeFocus ? "#2BE879" : "#2A4D3B")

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
                    color: "#1B3D2D"
                    Text {
                        anchors.centerIn: parent
                        text: "S"
                        color: "#7CF2AE"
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
                    color: "#B8D6C5"
                    selectionColor: "#2BE879"
                    selectedTextColor: "#04110B"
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
                        color: "#6F9884"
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
                        passwordCharacter: "●"
                        color: "#F0FCF5"
                        selectionColor: "#2BE879"
                        selectedTextColor: "#04110B"
                        font.family: "Ubuntu"
                        font.pixelSize: 15
                        clip: true
                        focus: true
                        KeyNavigation.backtab: userField

                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: "Password"
                            color: "#6F9884"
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
                    color: loginMouse.containsMouse ? "#37E983" : "#2BE879"

                    Text {
                        anchors.centerIn: parent
                        text: "→"
                        color: "#04110B"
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
            color: root.errorText !== "" ? "#FF8A97" : "#79A48E"
            font.family: "Ubuntu"
            font.pixelSize: 13
        }

        Text {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 2
            visible: typeof config !== "undefined" && String(config.liveHint) === "1"
            text: "Live session password: poyo_tesing404"
            color: "#7CF2AE"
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
            color: sessionMouse.containsMouse ? "#163528" : "#B30B1711"
            border.width: 1
            border.color: root.sessionMenuOpen ? "#2BE879" : "#213E30"

            Text {
                anchors.centerIn: parent
                text: "Desktop: " + root.sessionLabel(root.sessionIndex) + (root.sessionCount() > 1 ? "  \u25be" : "")
                color: "#B9D9C8"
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
            color: "#6F9884"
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
                    color: index === root.sessionIndex ? "#1F5A3D" : "#0F2119"
                    border.width: 1
                    border.color: index === root.sessionIndex ? "#2BE879" : "#254836"
                    Text {
                        anchors.centerIn: parent
                        text: model.name
                        color: "#E6F7EE"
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
                color: rebootMouse.containsMouse ? "#17382A" : "#0F2119"
                border.width: 1
                border.color: "#254836"

                Text {
                    anchors.centerIn: parent
                    text: "Restart"
                    color: "#D8EFE2"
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
                color: powerMouse.containsMouse ? "#17382A" : "#0F2119"
                border.width: 1
                border.color: "#254836"

                Text {
                    anchors.centerIn: parent
                    text: "Shut down"
                    color: "#D8EFE2"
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
        color: "#A6CDB8"
        font.family: "Ubuntu"
        font.pixelSize: 14
        font.weight: Font.DemiBold
    }

    Text {
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 34
        text: "Debian 12 base  ·  Dark Green Edition"
        color: "#6F9B85"
        font.family: "Ubuntu"
        font.pixelSize: 13
    }

    Connections {
        target: typeof sddm !== "undefined" ? sddm : null
        function onLoginFailed() { root.loginFailed(); }
        function onLoginSucceeded() { root.errorText = ""; }
    }

}
