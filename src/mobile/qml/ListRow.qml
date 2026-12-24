import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import OurNotesMobile

// An item in the library's list.
T.AbstractButton {
    id: row
    required property string key
    required property string title
    required property string subtitle
    required property string kind
    required property bool hasPdf
    required property bool here
    required property string cover
    required property string found
    required property var foundAt
    signal more()
    signal place()  // what was found, where it is
    implicitHeight: Math.max(76, content.implicitHeight + 20)
    Accessible.name: title
    background: Item {
        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: 6
            anchors.rightMargin: 6
            radius: 14
            color: Theme.ink
            opacity: row.down ? 0.06 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        }
        Rectangle {
            x: Theme.pad + 58
            y: parent.height - 1
            width: parent.width - x
            height: 1
            color: Theme.line
        }
    }
    contentItem: RowLayout {
        id: content
        spacing: 0
        Cover {
            Layout.leftMargin: Theme.pad
            Layout.rightMargin: 14
            Layout.alignment: Qt.AlignVCenter
            implicitWidth: 44
            implicitHeight: 56
            source: row.cover
            kind: row.kind
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignVCenter
            spacing: 4
            Text {
                Layout.fillWidth: true
                text: row.title
                textFormat: Text.PlainText
                color: Theme.ink
                font.pixelSize: Theme.body
                font.weight: Font.Medium
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }
            RowLayout {
                spacing: 5
                Icon {  // the PDF is on the server only
                    visible: row.hasPdf && !row.here
                    name: "cloud-down"
                    size: 15
                    color: Theme.faint
                }
                Text {
                    Layout.fillWidth: true
                    text: row.subtitle
                    textFormat: Text.PlainText
                    color: Theme.soft
                    font.pixelSize: 13
                    elide: Text.ElideRight
                }
            }
            T.AbstractButton {  // why it is among them; a note and a mark open there
                id: why
                objectName: "foundLine"
                readonly property bool leads: row.foundAt.note !== undefined || row.foundAt.mark !== undefined || row.foundAt.words !== undefined
                Layout.fillWidth: true
                visible: row.found !== ""
                enabled: leads
                Accessible.name: row.found
                topInset: -6
                bottomInset: -12
                containmentMask: QtObject {
                    function contains(p: point) : bool { return p.x >= 0 && p.x <= why.width && p.y >= -4 && p.y <= why.height + 10 }
                }
                implicitHeight: words.implicitHeight
                opacity: down ? 0.5 : 1
                onClicked: row.place()
                contentItem: Text {
                    id: words
                    text: leads ? "<font color=\"" + Theme.accent + "\">" + row.found.replace(":", ":</font>") : row.found
                    readonly property bool leads: why.leads
                    textFormat: Text.StyledText
                    color: Theme.soft
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                }
            }
        }
        IconButton {  // its notes, other files, fields
            visible: row.hasPdf && row.kind !== "attachment"
            name: "info"
            label: qsTr("Details")
            iconSize: 21
            color: Theme.faint
            Layout.rightMargin: 6
            onClicked: row.more()
        }
        Item { visible: !(row.hasPdf && row.kind !== "attachment"); implicitWidth: Theme.pad }
    }
}
