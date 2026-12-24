import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// An icon to touch; `on`: a tool in use.
T.AbstractButton {
    id: button
    property string name
    property string label: name
    property bool on: false
    property int iconSize: 24
    property color color: Theme.ink
    property real shift: 0   // of the icon, to the right: its lines end where the page's do
    property real round: 20  // of what is behind it
    focusPolicy: Qt.TabFocus  // (touched, it leaves the focus: a keyboard's Space would press it again)
    Accessible.name: label
    implicitWidth: Theme.touch
    implicitHeight: Theme.touch
    opacity: enabled ? 1 : 0.3
    contentItem: Item {
        Icon {
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: button.shift
            name: button.name
            size: button.iconSize
            color: button.on ? Theme.accent : button.color
            scale: button.down ? 0.9 : 1
            Behavior on scale { NumberAnimation { duration: Theme.quick } }
        }
    }
    background: Item {
        Rectangle {
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: button.shift / 2
            width: Math.min(40, button.width)
            height: 40
            radius: button.round
            color: button.on ? Theme.tint : Theme.ink
            opacity: button.on ? 1 : button.down ? 0.09 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        }
    }
}
