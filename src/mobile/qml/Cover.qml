import QtQuick
import OurNotesMobile

// An item's face in a list: its PDF's first page, or a sheet with the sign of its kind.
Item {
    id: cover
    property string source  // App.cover
    property string kind: "file"
    property real round: 5
    readonly property bool large: width > 70
    readonly property bool shown: page.status === Image.Ready
    Rectangle {
        anchors.fill: parent
        visible: !cover.shown
        radius: cover.round + 2
        // (as large as a page: a white one, with the sign small on it)
        color: cover.large ? Theme.surface : Qt.alpha(Theme.kindColor(cover.kind), Theme.dark ? 0.17 : 0.1)
        border.width: cover.large ? 1 : 0
        border.color: Theme.line
        Rectangle {
            visible: cover.large
            anchors.centerIn: parent
            width: 48
            height: 48
            radius: 14
            color: Qt.alpha(Theme.kindColor(cover.kind), Theme.dark ? 0.17 : 0.1)
        }
        Icon {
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
        source: cover.source
        fillMode: Image.PreserveAspectCrop
        verticalAlignment: Image.AlignTop
        mipmap: true
        opacity: cover.shown ? Theme.dark ? 0.88 : 1 : 0
        Behavior on opacity { NumberAnimation { duration: 180 } }
    }
    Rectangle {
        anchors.fill: parent
        visible: cover.shown
        color: "transparent"
        border.color: Theme.dark ? "#30ffffff" : "#24000000"
    }
}
