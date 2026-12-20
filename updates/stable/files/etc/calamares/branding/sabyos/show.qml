/*
 * sabyOS 1.3.10 Calamares slideshow - Xbox 360 dashboard style.
 */
import QtQuick 2.0;
import calamares.slideshow 1.0;

Presentation
{
    id: presentation

    /* Dark Xbox dashboard backdrop for the execution/progress page. */
    Rectangle {
        id: backdrop
        anchors.fill: parent
        z: -10
        gradient: Gradient {
            GradientStop { position: 0.0; color: "#0c130f" }
            GradientStop { position: 0.55; color: "#0f1712" }
            GradientStop { position: 1.0; color: "#0a2c19" }
        }
        Rectangle {
            width: parent.width; height: 2
            anchors.top: parent.top
            color: "#9bf00b"
            opacity: 0.55
        }
    }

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
            width: 480
            height: 288
            fillMode: Image.PreserveAspectFit
            anchors.centerIn: parent
        }
        Text {
            anchors.horizontalCenter: slideImage1.horizontalCenter
            anchors.top: slideImage1.bottom
            anchors.topMargin: 16
            width: 580
            horizontalAlignment: Text.Center
            wrapMode: Text.WordWrap
            color: "#E7EFEA"
            font.family: "Ubuntu"
            font.pixelSize: 14
            text: "<b>Welcome to sabyOS 1.3.10</b><br/>A green Xbox 360 style installer. Blade menu, silver edges and glossy green buttons.<br/>Your apps and files are copied to this computer."
        }
    }

    Slide {
        Image {
            id: slideImage2
            source: "slide2.png"
            width: 480
            height: 288
            fillMode: Image.PreserveAspectFit
            anchors.centerIn: parent
        }
        Text {
            anchors.horizontalCenter: slideImage2.horizontalCenter
            anchors.top: slideImage2.bottom
            anchors.topMargin: 16
            width: 580
            horizontalAlignment: Text.Center
            wrapMode: Text.WordWrap
            color: "#E7EFEA"
            font.family: "Ubuntu"
            font.pixelSize: 14
            text: "<b>Small and fast on low RAM</b><br/>The installer starts with 800 MB of RAM. Light desktop mode turns on by itself and no RAM swap is used.<br/>Choose only the apps you need to keep the installed OS small."
        }
    }

    Slide {
        Image {
            id: slideImage3
            source: "slide3.png"
            width: 480
            height: 288
            fillMode: Image.PreserveAspectFit
            anchors.centerIn: parent
        }
        Text {
            anchors.horizontalCenter: slideImage3.horizontalCenter
            anchors.top: slideImage3.bottom
            anchors.topMargin: 16
            width: 580
            horizontalAlignment: Text.Center
            wrapMode: Text.WordWrap
            color: "#E7EFEA"
            font.family: "Ubuntu"
            font.pixelSize: 14
            text: "<b>Store, updates and rollback</b><br/>sabyOS Store has the Green Bloom look. Pick the stable or beta update channel.<br/>Every update can be rolled back to the version before it."
        }
    }
}
