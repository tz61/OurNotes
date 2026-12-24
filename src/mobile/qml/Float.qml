import QtQuick
import QtQuick.Effects
import OurNotesMobile

// What a bar that floats over the page is drawn on.
Item {
    property real radius: 24
    RectangularShadow {
        anchors.fill: parent
        offset.y: 5
        radius: parent.radius
        blur: 26
        color: Theme.dark ? "#a0000000" : "#33101828"
    }
    Rectangle {
        anchors.fill: parent
        radius: parent.radius
        color: Theme.raised
        border.color: Theme.line
    }
    MouseArea { anchors.fill: parent; preventStealing: true }  // (the page under it is not touched)
}
