import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// A tag: its name, with a dot of its colour if it has one.
T.AbstractButton {
    id: chip
    property string hue: ""
    property bool on: false
    property bool closes: false  // tapped, it goes
    implicitWidth: words.implicitWidth + 24 + (hue === "" ? 0 : 16) + (closes ? 20 : 0)
    implicitHeight: 32
    Accessible.name: text
    background: Rectangle {
        radius: height / 2
        color: chip.on ? Theme.tint : Theme.surface
        border.color: chip.on ? Theme.accent : Theme.line
        Rectangle { anchors.fill: parent; radius: height / 2; color: Theme.ink; opacity: chip.down ? 0.07 : 0 }
    }
    contentItem: Item {
        Rectangle {
            visible: chip.hue !== ""
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            width: 10
            height: 10
            radius: 5
            color: chip.hue === "" ? "transparent" : chip.hue
        }
        Text {
            id: words
            anchors.fill: parent
            anchors.leftMargin: chip.hue === "" ? 12 : 28
            anchors.rightMargin: chip.closes ? 32 : 12
            verticalAlignment: Text.AlignVCenter
            text: chip.text
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: chip.on ? Theme.accent : Theme.ink
            font.pixelSize: Theme.small
            font.weight: chip.on ? Font.DemiBold : Font.Normal
        }
        Icon {
            visible: chip.closes
            x: parent.width - 26
            anchors.verticalCenter: parent.verticalCenter
            name: "close"
            size: 15
            color: Theme.accent
        }
    }
}
