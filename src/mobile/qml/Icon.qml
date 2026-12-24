import QtQuick
import OurNotesMobile

Item {
    id: icon
    property string name
    property color color: Theme.ink
    property int size: 24
    implicitWidth: size
    implicitHeight: size
    Image {
        anchors.fill: parent
        // (as many pixels as the screen has: lines stay sharp)
        sourceSize: Qt.size(Math.round(icon.size * Screen.devicePixelRatio), Math.round(icon.size * Screen.devicePixelRatio))
        source: icon.name === "" ? "" : "image://icon/" + icon.name + "/" + String(icon.color).slice(1)
    }
}
