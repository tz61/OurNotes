import QtQuick
import QtQuick.Controls.Material

// An icon to touch; `on`: a tool in use.
ToolButton {
    id: button
    property string name
    property bool on: false
    property int iconSize: 24
    property string label: name
    Accessible.name: label
    implicitWidth: 44
    implicitHeight: 48
    padding: 0
    opacity: enabled ? 1 : 0.35
    contentItem: Item {
        Image {
            anchors.centerIn: parent
            width: button.iconSize
            height: button.iconSize
            source: "image://icon/" + button.name + (button.Material.theme === Material.Dark ? "/dark" : "/light")
            sourceSize: Qt.size(Math.round(width * Screen.devicePixelRatio), Math.round(height * Screen.devicePixelRatio))
        }
    }
    background: Rectangle {
        anchors.centerIn: parent
        width: 40
        height: 40
        radius: 10
        color: button.on ? Qt.alpha(button.Material.accent, 0.28)
                         : button.down ? Qt.alpha(button.Material.foreground, 0.12) : "transparent"
    }
}
