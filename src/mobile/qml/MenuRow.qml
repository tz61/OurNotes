import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// A line of a PopMenu.
T.AbstractButton {
    id: row
    property string icon_: ""
    property bool chosen: false
    property bool danger: false
    property var menu: parent ? parent.menu : null
    readonly property color ink: danger ? Theme.danger : Theme.ink
    width: parent ? parent.width : implicitWidth
    implicitWidth: words.implicitWidth + 84
    implicitHeight: visible ? 48 : 0
    opacity: enabled ? 1 : 0.4
    Accessible.name: text
    onClicked: if (menu) menu.close()
    background: Rectangle {
        x: 6
        width: parent.width - 12
        height: parent.height
        radius: 10
        color: Theme.ink
        opacity: row.down ? 0.07 : 0
    }
    contentItem: Item {
        Text {
            id: words
            x: 18
            width: Math.min(implicitWidth, parent.width - 66)
            anchors.verticalCenter: parent.verticalCenter
            text: row.text
            textFormat: Text.PlainText
            color: row.ink
            font.pixelSize: Theme.body
            font.weight: row.chosen ? Font.DemiBold : Font.Normal
            elide: Text.ElideRight
        }
        Icon {
            anchors.right: parent.right
            anchors.rightMargin: 18
            anchors.verticalCenter: parent.verticalCenter
            name: row.chosen ? "check" : row.icon_
            size: 21
            color: row.chosen ? Theme.accent : row.danger ? Theme.danger : Theme.soft
        }
    }
}
