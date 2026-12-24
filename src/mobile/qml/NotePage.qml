import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// A note, to read.
AppPage {
    id: page
    objectName: "notePage"
    required property string key
    title: { App.revision; return App.noteTitle(page.key) }
    function load() { App.showNote(text.textDocument, key, Theme.ink) }
    Component.onCompleted: load()
    readonly property bool dark: Theme.dark
    onDarkChanged: load()
    Connections {
        target: App
        function onRevisionChanged() { page.load() }
    }

    Rectangle { anchors.fill: parent; color: Theme.surface }
    Flickable {
        maximumFlickVelocity: 8000  // (iOS: 2500 without it)
        id: flick
        anchors.fill: parent
        topMargin: bar.height
        property real above: topMargin  // (it changes as the device is turned: the top stays in sight)
        onTopMarginChanged: { if (contentY <= 2 - above) contentY = -topMargin; above = topMargin }
        contentWidth: width
        contentHeight: text.height + 48 + window.safeBottom
        readonly property real gone: contentY + topMargin
        TextEdit {
            id: text
            objectName: "noteText"
            x: Math.max(20 + window.safeLeft, (flick.width - width) / 2)
            y: 8
            width: Math.min(flick.width - 40 - window.safeLeft - window.safeRight, 820)
            readOnly: true
            textFormat: TextEdit.RichText
            wrapMode: TextEdit.Wrap
            color: Theme.ink
            font.pixelSize: Theme.body
            onLinkActivated: link => { if (/^https?:/.test(link)) Qt.openUrlExternally(link) }
        }
        T.ScrollIndicator.vertical: Slim {}
    }
    TopBar {
        id: bar
        ground: Theme.surface
        title: page.title
        titleShown: Math.max(0, Math.min(1, (flick.gone - 40) / 24))
        raised: flick.gone > 4
        onBack: window.leave()
    }
}
