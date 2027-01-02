import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import OurNotesMobile

// A row of a Card: an icon, words, and at its end what is given (a switch, a value), or an
// arrow where a touch leads somewhere.
T.AbstractButton {
    id: row
    property string icon_: ""
    property color iconColor: Theme.accent
    property string subtitle
    property string value
    property bool leads: false
    property bool line: false  // over it, between it and the row before
    property color ink: Theme.ink
    property int lines: 2
    default property alias extra: end.data
    width: parent ? parent.width : 0
    // (of the words themselves: the layout, asked while it is at work, would answer once more)
    implicitHeight: Math.max(54, title.implicitHeight + (under.text !== "" ? words.spacing + under.implicitHeight : 0) + 22)
    enabled: true
    Accessible.name: text
    background: Item {
        Rectangle {
            visible: row.line
            x: row.icon_ === "" ? 16 : 56
            width: parent.width - x
            height: 1
            color: Theme.line
        }
        Rectangle {
            anchors.fill: parent
            anchors.margins: 4
            radius: 12
            color: Theme.ink
            opacity: row.down ? 0.06 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        }
    }
    contentItem: RowLayout {
        spacing: 0
        Rectangle {
            visible: row.icon_ !== ""
            Layout.leftMargin: 14
            Layout.rightMargin: 12
            implicitWidth: 30
            implicitHeight: 30
            radius: 9
            color: Qt.alpha(row.iconColor, Theme.dark ? 0.2 : 0.12)
            Icon { anchors.centerIn: parent; name: row.icon_; size: 19; color: row.iconColor }
        }
        ColumnLayout {
            id: words
            Layout.fillWidth: true
            Layout.leftMargin: row.icon_ === "" ? 16 : 0
            Layout.rightMargin: 8
            spacing: 2
            Text {
                id: title
                Layout.fillWidth: true
                text: row.text
                textFormat: Text.PlainText
                color: row.ink
                font.pixelSize: Theme.body
                wrapMode: Text.Wrap
                maximumLineCount: row.lines
                elide: Text.ElideRight
            }
            Text {
                id: under
                Layout.fillWidth: true
                visible: text !== ""
                text: row.subtitle
                textFormat: Text.PlainText
                color: Theme.soft
                font.pixelSize: 13
                wrapMode: Text.Wrap
                maximumLineCount: 3
                elide: Text.ElideRight
            }
        }
        Text {
            visible: text !== ""
            Layout.rightMargin: row.leads ? 4 : 16
            Layout.maximumWidth: row.width * 0.55
            text: row.value
            textFormat: Text.PlainText
            color: Theme.soft
            font.pixelSize: 15
            elide: Text.ElideRight
        }
        Item {
            id: end
            visible: children.length > 0
            Layout.rightMargin: 14
            implicitWidth: childrenRect.width
            implicitHeight: childrenRect.height
        }
        Icon {
            visible: row.leads
            Layout.rightMargin: 12
            name: "next"
            size: 18
            color: Theme.faint
        }
    }
}
