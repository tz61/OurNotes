import QtQuick
import OurNotesMobile

// One of a few: words side by side, the chosen one on a sheet that slides under it.
Rectangle {
    id: segments
    property var model: []
    property int current: 0
    signal chosen(int index)
    implicitHeight: 38
    radius: 11
    color: Theme.fill
    Rectangle {
        visible: segments.model.length > 0
        x: 3 + segments.current * width
        y: 3
        width: (parent.width - 6) / Math.max(1, segments.model.length)
        height: parent.height - 6
        radius: 9
        color: Theme.dark ? "#4a4f5a" : "#ffffff"
        border.color: Theme.line
        Behavior on x { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
    }
    Row {
        anchors.fill: parent
        anchors.margins: 3
        Repeater {
            model: segments.model
            Item {
                required property string modelData
                required property int index
                width: (segments.width - 6) / segments.model.length
                height: parent.height
                Accessible.role: Accessible.PageTab
                Accessible.name: modelData
                Accessible.onPressAction: tap.tapped()
                Text {
                    anchors.fill: parent
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: parent.modelData
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: segments.current === parent.index ? Theme.ink : Theme.soft
                    font.pixelSize: Theme.small
                    font.weight: segments.current === parent.index ? Font.DemiBold : Font.Normal
                }
                TapHandler { id: tap; onTapped: { segments.current = parent.index; segments.chosen(parent.index) } }
            }
        }
    }
}
