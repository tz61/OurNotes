import QtQuick
import OurNotesMobile

// A row of a Card: how much of something is used, in words and as a bar.
Item {
    id: row
    property string text
    property string value
    property string subtitle
    property real part: 0  // 0..1
    property bool line: true
    width: parent ? parent.width : 0
    height: visible ? words.height + (about.visible ? about.height + 4 : 0) + 42 : 0
    Rectangle { visible: row.line; x: 16; width: parent.width - x; height: 1; color: Theme.line }
    Text {
        id: words
        x: 16
        y: 13
        width: parent.width - 32 - (amount.visible ? amount.width + 12 : 0)
        text: row.text
        textFormat: Text.PlainText
        color: Theme.ink
        font.pixelSize: Theme.body
        elide: Text.ElideRight
    }
    Text {
        id: amount
        visible: text !== ""
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.baseline: words.baseline
        width: Math.min(implicitWidth, parent.width * 0.62)
        text: row.value
        textFormat: Text.PlainText
        color: Theme.soft
        font.pixelSize: 13
        elide: Text.ElideRight
    }
    Rectangle {
        id: bar
        x: 16
        y: words.y + words.height + 9
        width: parent.width - 32
        height: 8
        radius: 4
        color: Theme.fill
        Rectangle {
            readonly property real part: Math.max(0.02, Math.min(1, row.part))
            width: parent.width * part
            height: parent.height
            radius: 4
            color: part > 0.9 ? Theme.danger : Theme.accent
        }
    }
    Text {
        id: about
        visible: text !== ""
        x: 16
        y: bar.y + bar.height + 7
        width: parent.width - 32
        text: row.subtitle
        textFormat: Text.PlainText
        color: Theme.soft
        font.pixelSize: 13
        elide: Text.ElideRight
    }
}
