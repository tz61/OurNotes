import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// Colours to choose from.
Row {
    id: dots
    property var colors: []
    property string current
    property int size: 26
    property int each: 36  // the width of one, to touch
    signal chosen(string color)
    Repeater {
        model: dots.colors
        T.AbstractButton {
            id: dot
            required property string modelData
            readonly property bool on: modelData === dots.current
            implicitWidth: dots.each
            implicitHeight: 44
            Accessible.name: modelData
            onClicked: dots.chosen(modelData)
            contentItem: Item {
                Rectangle {
                    anchors.centerIn: parent
                    width: dots.size
                    height: dots.size
                    radius: width / 2
                    color: dot.modelData
                    scale: dot.down ? 0.88 : 1
                    Behavior on scale { NumberAnimation { duration: Theme.quick } }
                }
                Rectangle {
                    anchors.centerIn: parent
                    visible: dot.on
                    width: dots.size + 8
                    height: width
                    radius: width / 2
                    color: "transparent"
                    border.color: dot.modelData
                    border.width: 2
                }
            }
        }
    }
}
