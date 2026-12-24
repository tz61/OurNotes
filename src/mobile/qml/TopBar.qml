import QtQuick
import OurNotesMobile

// The bar at the top of a page, under the system's: the way back, a title, buttons. What
// scrolls goes under it; `raised` then sets it off.
Item {
    id: bar
    property string title
    property string subtitle
    property real titleShown: 1  // 0..1: comes as a page's own large title goes
    property bool raised: false
    property bool leads: true    // a way back
    property bool middle: true   // the title's place, as long as it has room there
    property color ground: Theme.ground
    property alias before: start.data  // in place of the way back
    default property alias buttons: end.data
    readonly property real buttonsWidth: end.width
    signal back()
    width: parent ? parent.width : 0
    height: window.safeTop + Theme.bar
    z: 10
    Rectangle { anchors.fill: parent; color: bar.ground }
    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.line
        opacity: bar.raised ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
    }
    MouseArea { anchors.fill: parent }  // (nothing under it is touched)
    Item {
        anchors.fill: parent
        anchors.topMargin: window.safeTop
        anchors.leftMargin: window.safeLeft + 6
        anchors.rightMargin: window.safeRight + 6
        Row {
            id: start
            anchors.verticalCenter: parent.verticalCenter
            IconButton {
                visible: bar.leads
                objectName: "back"
                name: "back"
                shift: -5
                label: qsTr("Back")
                onClicked: bar.back()
            }
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            readonly property real side: Math.max(start.width, end.width) + 8
            readonly property bool centred: bar.middle && parent.width - 2 * side > 120
            x: centred ? side : start.width + 8
            width: centred ? parent.width - 2 * side : parent.width - start.width - end.width - 16
            opacity: bar.titleShown
            visible: opacity > 0
            Text {
                objectName: "barTitle"
                width: parent.width
                horizontalAlignment: parent.centred ? Text.AlignHCenter : Text.AlignLeft
                text: bar.title
                textFormat: Text.PlainText
                color: Theme.ink
                font.pixelSize: bar.subtitle === "" ? Theme.head : 15
                font.weight: Font.DemiBold
                elide: Text.ElideRight
            }
            Text {
                width: parent.width
                visible: text !== ""
                horizontalAlignment: parent.centred ? Text.AlignHCenter : Text.AlignLeft
                text: bar.subtitle
                textFormat: Text.PlainText
                color: Theme.soft
                font.pixelSize: Theme.tiny
                elide: Text.ElideRight
            }
        }
        Row {
            id: end
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
        }
    }
}
