import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// How thick a line is: three to choose from.
Row {
    id: widths
    property real current
    property color ink: Theme.ink
    signal chosen(real width)
    spacing: 6
    Repeater {
        model: [1, 2, 4]  // (schema::kLineWidths)
        T.AbstractButton {
            id: thick
            required property int index
            required property int modelData
            objectName: "width-" + modelData
            implicitWidth: 62
            implicitHeight: 44
            focusPolicy: Qt.NoFocus
            Accessible.name: [qsTr("Thin"), qsTr("Medium"), qsTr("Thick")][index]
            onClicked: widths.chosen(modelData)
            background: Rectangle {
                anchors.fill: parent
                anchors.margins: 4
                radius: 12
                color: widths.current === thick.modelData ? Theme.tint : "transparent"
            }
            contentItem: Item {
                Rectangle {
                    anchors.centerIn: parent
                    width: 32
                    height: 1.5 * thick.modelData
                    radius: height / 2
                    color: widths.ink
                }
            }
        }
    }
}
