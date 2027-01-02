import QtQuick
import OurNotesMobile

// An item's face in a list: its PDF's first page, a note's first words, or a sheet with the
// sign of its kind.
Item {
    id: cover
    property string source  // App.cover
    property string kind: "file"
    property string heading  // of a note, over
    property string words    // its words: a small sheet of it, where there are any
    property real round: large ? 5 : 4
    readonly property bool large: width > 70
    readonly property bool shown: page.status === Image.Ready
    Rectangle {
        anchors.fill: parent
        visible: !cover.shown
        radius: cover.round
        // (as large as a page: a white one, with the sign small on it)
        color: cover.large ? Theme.surface : Qt.alpha(Theme.kindColor(cover.kind), Theme.dark ? 0.17 : 0.1)
        border.width: cover.large ? 1 : 0
        border.color: Theme.line
        Item {  // (as small as a page's are on its cover: to know it by, not to read)
            id: sheet
            visible: cover.large && cover.words !== ""
            anchors.fill: parent
            anchors.margins: 9
            clip: true
            Text {
                id: over
                width: parent.width
                text: cover.heading
                textFormat: Text.PlainText
                color: Theme.ink
                font.pixelSize: 9
                font.weight: Font.Bold
                wrapMode: Text.Wrap
                maximumLineCount: 3
                elide: Text.ElideRight
            }
            Text {
                y: over.height + 4
                width: parent.width
                height: parent.height - y
                text: cover.words
                textFormat: Text.PlainText
                color: Theme.soft
                font.pixelSize: 7
                lineHeight: 1.25
                wrapMode: Text.Wrap
                elide: Text.ElideRight
            }
        }
        Rectangle {
            visible: cover.large && !sheet.visible
            anchors.centerIn: parent
            width: 48
            height: 48
            radius: 14
            color: Qt.alpha(Theme.kindColor(cover.kind), Theme.dark ? 0.17 : 0.1)
        }
        Icon {
            visible: !sheet.visible
            anchors.centerIn: parent
            size: cover.large ? 26 : Math.round(parent.width * 0.55)
            name: Theme.kindIcon(cover.kind)
            color: Theme.kindColor(cover.kind)
        }
    }
    Image {
        id: page
        anchors.fill: parent
        asynchronous: true
        sourceSize.width: Math.ceil(cover.width)
        source: cover.source === "" || cover.width <= 0 || cover.height <= 0 ? "" : cover.source + "?" + Math.round(1000 * cover.round / Math.max(1, cover.width)) + "x"
            + Math.round(1000 * cover.height / Math.max(1, cover.width))
        fillMode: Image.PreserveAspectCrop
        verticalAlignment: Image.AlignTop
        mipmap: true
        opacity: cover.shown ? Theme.dark ? 0.88 : 1 : 0
        Behavior on opacity { NumberAnimation { duration: 180 } }
    }
    Rectangle {
        anchors.fill: parent
        visible: cover.shown
        radius: cover.round
        color: "transparent"
        border.color: Theme.dark ? "#30ffffff" : "#1f000000"
    }
}
