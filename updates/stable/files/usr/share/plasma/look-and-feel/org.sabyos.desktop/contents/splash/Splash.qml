/*
 * sabyOS 1.3.10 boot splash
 */
import QtQuick 2.15
import QtQuick.Window 2.2

Rectangle {
    id: root
    color: "#050A08"
    property int stage

    Rectangle {
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#081812" }
            GradientStop { position: 0.55; color: "#050C09" }
            GradientStop { position: 1.0; color: "#020504" }
        }
    }

    // Green bloom glow
    Rectangle {
        width: parent.width * 0.62
        height: width
        radius: width / 2
        x: parent.width * 0.36
        y: parent.height * 0.10
        color: "#1C6B45"
        opacity: 0.35
    }

    Item {
        id: content
        anchors.fill: parent
        opacity: 0

        Image {
            id: logo
            width: Math.min(parent.width, parent.height) * 0.20
            height: width
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: -30
            source: "file:///usr/share/pixmaps/sabyos-logo.png"
            sourceSize.width: width
            sourceSize.height: height
            smooth: true
        }

        Text {
            anchors.top: logo.bottom
            anchors.topMargin: 26
            anchors.horizontalCenter: parent.horizontalCenter
            text: "sabyOS"
            color: "#ECFBF2"
            font.family: "Ubuntu"
            font.pixelSize: Math.max(30, Math.round(root.height * 0.042))
            font.weight: Font.Bold
            font.letterSpacing: 2
        }

        Text {
            anchors.top: logo.bottom
            anchors.topMargin: 86
            anchors.horizontalCenter: parent.horizontalCenter
            text: "VERSION 1.3.10  ·  GREEN BLOOM"
            color: "#7FC9A2"
            font.family: "Ubuntu"
            font.pixelSize: Math.max(11, Math.round(root.height * 0.013))
            font.letterSpacing: 3
        }

        Item {
            id: busyIndicator
            width: 28
            height: 28
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Math.round(root.height * 0.16)

            Rectangle {
                width: 8
                height: 8
                radius: 0
                color: "#43F08A"
                x: 10
                y: 0
                transform: Rotation {
                    origin.x: 4
                    origin.y: 14
                    angle: timer.angle
                }
            }
            Timer {
                id: timer
                interval: 16
                repeat: true
                running: true
                property real angle: 0
                onTriggered: angle = (angle + 8) % 360
            }
        }
    }

    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 26
        text: "Built on Debian 12  ·  Dark Green Edition"
        color: "#5D8B73"
        font.family: "Ubuntu"
        font.pixelSize: 12
        font.letterSpacing: 1
    }

    OpacityAnimator {
        id: introAnimation
        running: false
        target: content
        from: 0
        to: 1
        duration: 700
        easing.type: Easing.InOutQuad
    }

    onStageChanged: {
        if (stage == 2) {
            introAnimation.running = true
        }
    }

    Component.onCompleted: introAnimation.running = true
}
