import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// How fast PDFs are read aloud, to choose from.
Grid {
    id: paces
    property real current: 1
    signal chosen(real speed)
    function name(speed) { return Number(speed.toFixed(2)) + "\u00d7" }
    readonly property real each: (width - (columns - 1) * columnSpacing) / columns
    columns: 5
    columnSpacing: 6
    rowSpacing: 6
    Repeater {
        model: App.readAloudSpeeds
        T.AbstractButton {
            id: pace
            required property real modelData
            readonly property bool on: Math.abs(modelData - paces.current) < 0.005
            objectName: "pace"
            width: paces.each
            height: 40
            focusPolicy: Qt.NoFocus
            text: paces.name(modelData)
            Accessible.name: text
            Accessible.role: Accessible.RadioButton
            Accessible.checked: on
            onClicked: paces.chosen(modelData)
            background: Rectangle {
                radius: 12
                color: pace.on ? Theme.tint : Theme.fill
                border.color: pace.on ? Theme.accent : "transparent"
                Rectangle { anchors.fill: parent; radius: 12; color: Theme.ink; opacity: pace.down ? 0.07 : 0 }
            }
            contentItem: Text {
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                text: pace.text
                textFormat: Text.PlainText
                color: pace.on ? Theme.accent : Theme.ink
                font.pixelSize: 15
                font.weight: pace.on ? Font.DemiBold : Font.Normal
            }
        }
    }
}
