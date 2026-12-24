import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// A button with words. kind: "main", "quiet" or "danger".
T.AbstractButton {
    id: button
    property string kind: "main"
    property string icon_: ""
    property string label: text
    property bool waits: false  // turns while what it began goes on
    readonly property color ink: !enabled && !waits ? Theme.faint : kind === "main" ? Theme.overAccent : kind === "danger" ? Theme.danger : Theme.accent
    readonly property real beside: icon_ === "" && !waits ? 0 : 28  // the icon's
    implicitWidth: Math.max(88, words.implicitWidth + beside + 36)
    implicitHeight: 48
    Accessible.name: label
    contentItem: Item {
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 8
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                visible: name !== ""
                name: button.waits ? "sync" : button.icon_
                size: 20
                color: button.ink
                property real turn: 0
                rotation: button.waits ? turn : 0  // (upright once it ends, wherever it was)
                NumberAnimation on turn {
                    running: button.waits
                    from: 0; to: 360; duration: 1100
                    loops: Animation.Infinite
                }
            }
            Text {
                id: words
                width: Math.min(implicitWidth, button.width - button.beside - 20)
                elide: Text.ElideRight
                anchors.verticalCenter: parent.verticalCenter
                visible: text !== ""
                text: button.text
                textFormat: Text.PlainText
                color: button.ink
                font.pixelSize: Theme.body
                font.weight: Font.DemiBold
            }
        }
    }
    background: Rectangle {
        radius: 14
        color: !button.enabled && !button.waits ? Theme.fill : button.kind === "main" ? Theme.accent : button.kind === "danger" ? Qt.alpha(Theme.danger, 0.12) : Theme.tint
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: "black"
            opacity: button.down ? 0.12 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        }
    }
    scale: down ? 0.98 : 1
    Behavior on scale { NumberAnimation { duration: Theme.quick } }
}
