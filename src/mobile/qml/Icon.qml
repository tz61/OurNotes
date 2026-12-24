import QtQuick
import OurNotesMobile

Image {
    property string name
    property color color: Theme.ink
    property int size: 24
    width: size
    height: size
    // (as many pixels as the screen has: lines stay sharp)
    sourceSize: Qt.size(Math.round(size * Screen.devicePixelRatio), Math.round(size * Screen.devicePixelRatio))
    source: name === "" ? "" : "image://icon/" + name + "/" + String(color).slice(1)
}
