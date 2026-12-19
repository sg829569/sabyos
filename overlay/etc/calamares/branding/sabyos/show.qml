/*
 * sabyOS 1.0.0 Calamares slideshow
 */
import QtQuick 2.0;
import calamares.slideshow 1.0;

Presentation
{
    id: presentation

    Timer {
        interval: 9000
        repeat: true
        running: true
        onTriggered: presentation.goToNextSlide()
    }

    Slide {
        Image {
            id: slideImage1
            source: "slide1.png"
            width: 467
            height: 280
            fillMode: Image.PreserveAspectCrop
            anchors.centerIn: parent
        }
        Text {
            anchors.horizontalCenter: slideImage1.horizontalCenter
            anchors.top: slideImage1.bottom
            anchors.topMargin: 16
            width: 560
            horizontalAlignment: Text.Center
            wrapMode: Text.WordWrap
            color: "#E8F6EE"
            font.pixelSize: 14
            text: "<b>Welcome to sabyOS 1.0.0</b><br/>A classic green desktop built on Debian 12. It also runs in VMware.<br/>Your files, apps and settings are copied to this computer."
        }
    }

    Slide {
        Image {
            id: slideImage2
            source: "slide2.png"
            width: 467
            height: 280
            fillMode: Image.PreserveAspectCrop
            anchors.centerIn: parent
        }
        Text {
            anchors.horizontalCenter: slideImage2.horizontalCenter
            anchors.top: slideImage2.bottom
            anchors.topMargin: 16
            width: 560
            horizontalAlignment: Text.Center
            wrapMode: Text.WordWrap
            color: "#E8F6EE"
            font.pixelSize: 14
            text: "<b>Windows 11 style, fully green</b><br/>Centered taskbar, Start menu, dark green windows and folders.<br/>Everything is ready after the first restart."
        }
    }

    Slide {
        Image {
            id: slideImage3
            source: "slide3.png"
            width: 467
            height: 280
            fillMode: Image.PreserveAspectCrop
            anchors.centerIn: parent
        }
        Text {
            anchors.horizontalCenter: slideImage3.horizontalCenter
            anchors.top: slideImage3.bottom
            anchors.topMargin: 16
            width: 560
            horizontalAlignment: Text.Center
            wrapMode: Text.WordWrap
            color: "#E8F6EE"
            font.pixelSize: 14
            text: "<b>Free and open source</b><br/>sabyOS uses Debian 12, KDE Plasma and free software.<br/>Updates and extra apps are available in Discover."
        }
    }
}
