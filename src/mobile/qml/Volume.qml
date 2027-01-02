import QtQuick
import OurNotesMobile

// How loud PDFs are read aloud, all of them, on this device: moved, and it is heard at once. As far
// as the voice that is chosen gets.
Slide {
    rightPadding: 62
    from: 0.1
    to: App.readAloudLoudest
    stepSize: 0.05
    value: App.readAloudVolume
    onMoved: App.readAloudVolume = value
    onPressedChanged: if (!pressed) App.keepReadAloudVolume()
    Accessible.name: qsTr("Volume")
    Icon { x: 13; anchors.verticalCenter: parent.verticalCenter; name: "read-aloud"; size: 20; color: Theme.soft }
    Text {
        objectName: "volumeSaid"
        anchors.right: parent.right
        anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        text: Math.round(App.readAloudVolume * 100) + "%"
        textFormat: Text.PlainText
        color: Theme.soft
        font.pixelSize: 14
    }
}
