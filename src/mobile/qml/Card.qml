import QtQuick
import OurNotesMobile

// Rows that belong together, with a heading over them and a remark under them.
Column {
    id: card
    property string title
    property string remark
    property alias color: ground.color
    default property alias rows: inside.data
    width: parent ? parent.width : 0
    Text {
        visible: text !== ""
        width: parent.width
        leftPadding: 4
        bottomPadding: 8
        text: card.title
        textFormat: Text.PlainText
        color: Theme.soft
        font.pixelSize: 13
        font.weight: Font.DemiBold
        elide: Text.ElideRight
    }
    Rectangle {
        id: ground
        width: parent.width
        height: inside.height
        radius: 16
        color: Theme.surface
        Column {
            id: inside
            width: parent.width
        }
    }
    Text {
        visible: text !== ""
        width: parent.width
        leftPadding: 4
        rightPadding: 4
        topPadding: 8
        text: card.remark
        textFormat: Text.PlainText
        color: Theme.soft
        font.pixelSize: 13
        lineHeight: 1.15
        wrapMode: Text.Wrap
    }
}
