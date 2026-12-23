import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import OurNotesMobile

// A note, to read.
Page {
    id: page
    objectName: "notePage"
    required property string key
    function load() { App.showNote(text.textDocument, key, page.Material.foreground) }
    Component.onCompleted: load()
    Material.onThemeChanged: load()
    Connections {
        target: App
        function onRevisionChanged() { page.load() }
    }

    header: ToolBar {
        topPadding: window.safeTop
        leftPadding: window.safeLeft + 4
        rightPadding: window.safeRight + 4
        RowLayout {
            anchors.fill: parent
            IconButton { name: "prev"; label: qsTr("Back"); onClicked: page.StackView.view.pop() }
            Label {
                Layout.fillWidth: true
                text: { App.revision; return App.noteTitle(page.key) }
                textFormat: Text.PlainText
                elide: Text.ElideRight
                font.pixelSize: 17
            }
        }
    }

    Flickable {
        maximumFlickVelocity: 8000  // (iOS: 2500 without it)
        id: flick
        anchors.fill: parent
        contentWidth: width
        contentHeight: text.height + 32 + window.safeBottom
        TextEdit {
            id: text
            objectName: "noteText"
            x: Math.max(16 + window.safeLeft, (flick.width - width) / 2)
            y: 12
            width: Math.min(flick.width - 32 - window.safeLeft - window.safeRight, 860)
            readOnly: true
            textFormat: TextEdit.RichText
            wrapMode: TextEdit.Wrap
            color: page.Material.foreground
            font.pixelSize: 16
            onLinkActivated: link => { if (/^https?:/.test(link)) Qt.openUrlExternally(link) }
        }
        ScrollBar.vertical: ScrollBar {}
    }
}
