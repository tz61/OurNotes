import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import OurNotesMobile

// An item in the library's list. Moved to the left by a finger (`aside`, below 0) it shows two
// buttons at its end; moved on (`far`), the last of them takes all the room.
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
    required property string added  // when, "2026-12-23 19:12"
    required property string web    // a web page's address: a touch opens it
    property bool trashed: false  // in the trash: to be restored, or deleted for good
    readonly property bool more_: !trashed && (hasPdf && kind !== "attachment" || web !== "")  // a touch leads elsewhere than to its details
    property real aside: 0
    property bool held: false  // the menu that is open is about it
    property bool far: false
    readonly property real buttonsWidth: 156
    signal move()
    signal remove()
    signal more()
    signal place()  // what was found, where it is
    // (every row the same, whatever its title: the lines under it stay in line from one to the
    // next. A line's height is given, since that of Chinese would be another)
    readonly property real titleLine: 21
    implicitHeight: Math.max(80, content.implicitHeight + 18)
    Accessible.name: title
    background: Item {
        Rectangle {
            anchors.fill: parent
            anchors.leftMargin: 6
            anchors.rightMargin: 6
            radius: 14
            color: Theme.ink
            opacity: row.held ? 0.08 : row.down && row.aside === 0 ? 0.06 : 0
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
    Item {
        id: buttons
        z: 1
        visible: row.aside < 0
        x: row.width + row.aside
        width: Math.max(row.buttonsWidth, -row.aside)
        height: row.height - 1
        component Side: T.AbstractButton {
            id: side
            property color ground
            property string icon_
            height: parent.height
            Accessible.name: text
            clip: true
            background: Rectangle { color: side.ground; Rectangle { anchors.fill: parent; color: "black"; opacity: side.down ? 0.15 : 0 } }
            contentItem: Item {
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    x: (row.buttonsWidth / 2 - width) / 2
                    spacing: 4
                    Icon { anchors.horizontalCenter: parent.horizontalCenter; name: side.icon_; size: 22; color: Theme.overAccent }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: side.text; color: Theme.overAccent; font.pixelSize: 12; font.weight: Font.DemiBold }
                }
            }
        }
        Side {
            objectName: "sideMove"
            width: buttons.width - away.width
            ground: Theme.accent
            icon_: row.trashed ? "undo" : "folder"
            text: row.trashed ? qsTr("Restore") : qsTr("Move")
            onClicked: row.move()
        }
        Side {
            id: away
            objectName: "sideDelete"
            anchors.right: parent.right
            width: buttons.width * part
            property real part: row.far ? 1 : 0.5
            Behavior on part { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
            ground: Theme.danger
            icon_: "trash"
            text: qsTr("Delete")
            onClicked: row.remove()
        }
    }
    contentItem: RowLayout {
        id: content
        transform: Translate { x: row.aside }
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
                id: heading
                objectName: "rowTitle"
                Layout.fillWidth: true
                Layout.preferredHeight: 2 * row.titleLine
                verticalAlignment: Text.AlignVCenter
                lineHeightMode: Text.FixedHeight
                lineHeight: row.titleLine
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
                Layout.preferredHeight: 16
                Layout.maximumHeight: 16
                Icon {  // the PDF is on the server only
                    visible: row.hasPdf && !row.here
                    name: "cloud-down"
                    size: 15
                    color: Theme.faint
                }
                Text {
                    objectName: "rowSubtitle"
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignBaseline
                    text: row.subtitle
                    textFormat: Text.PlainText
                    color: Theme.soft
                    font.pixelSize: 13
                    elide: Text.ElideRight
                }
                Text {  // to the row's end, under the button there: no line more for it
                    objectName: "added"
                    Layout.alignment: Qt.AlignBaseline
                    Layout.leftMargin: 5
                    Layout.rightMargin: row.more_ ? -33 : 0
                    text: row.added
                    textFormat: Text.PlainText
                    color: Theme.faint
                    font.pixelSize: 12
                    font.features: { "tnum": 1 }
                }
            }
            T.AbstractButton {  // why it is among them; a note and a mark open there
                id: why
                objectName: "foundLine"
                readonly property bool leads: row.foundAt.note !== undefined || row.foundAt.mark !== undefined || row.foundAt.words !== undefined
                Layout.fillWidth: true
                visible: row.found !== ""
                enabled: leads && !row.trashed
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
            visible: row.more_
            Layout.alignment: Qt.AlignTop
            Layout.topMargin: 9 + row.titleLine - 22  // (its middle is the title's)
            objectName: "rowInfo"
            name: "info"
            label: qsTr("Details")
            iconSize: 21
            color: Theme.faint
            Layout.rightMargin: 6
            onClicked: row.more()
        }
        Item { visible: !row.more_; implicitWidth: Theme.pad }
    }
}
