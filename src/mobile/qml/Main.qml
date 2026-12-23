import QtQuick
import QtQuick.Controls.Material
import OurNotesMobile

ApplicationWindow {
    id: window
    objectName: "window"
    visible: true
    width: 420
    height: 860
    title: "OurNotes"
    flags: Qt.Window | Qt.ExpandedClientAreaHint | Qt.NoTitleBarBackgroundHint
    Material.theme: Application.styleHints.colorScheme === Qt.Dark ? Material.Dark : Material.Light
    Material.accent: Material.Blue
    Material.primary: Material.theme === Material.Dark ? "#26252a" : "#eef2f8"
    readonly property bool wide: width >= 800

    readonly property bool darkTheme: Material.theme === Material.Dark
    onDarkThemeChanged: App.setDarkTheme(darkTheme)
    Component.onCompleted: App.setDarkTheme(darkTheme)

    // (each page keeps clear of the system's bars itself, so that its colours go under them)
    topPadding: 0; bottomPadding: 0; leftPadding: 0; rightPadding: 0
    // what may be under the system's bars and a camera's hole
    readonly property real safeTop: SafeArea.margins.top
    readonly property real safeBottom: SafeArea.margins.bottom
    readonly property real safeLeft: SafeArea.margins.left
    readonly property real safeRight: SafeArea.margins.right

    function openItem(key) {
        const pdf = App.pdfOf(key)
        if (pdf !== "")
            openPdf(pdf)
        else
            stack.push("ItemPage.qml", { key: key })
    }
    function openPdf(key) { stack.push("ReaderPage.qml", { key: key }) }
    function openNote(key) { stack.push("NotePage.qml", { key: key }) }
    function openSettings() { stack.push("SettingsPage.qml") }
    function say(message) {
        toast.text = message
        toast.open()
    }

    // Back (Android's, Escape): what is open over the page is closed, then the page. Qt's
    // popups do not take the back key; each tells here that it opens. True: something closed.
    property var popup: null
    function back() {
        if (popup && popup.visible) {
            popup.reject ? popup.reject() : popup.close()
            return true
        }
        if (stack.depth === 1)
            return false
        stack.pop()
        return true
    }

    StackView {
        id: stack
        objectName: "stack"
        anchors.fill: parent
        initialItem: LibraryPage {}
        focus: true
        Keys.onBackPressed: event => event.accepted = window.back()
        Keys.onEscapePressed: window.back()
    }

    // (also where Android's back goes when nothing took the key, as with a popup open)
    onClosing: close => { if (back()) close.accepted = false }

    Popup {
        id: toast
        objectName: "toast"
        property alias text: message.text
        parent: Overlay.overlay
        x: (parent.width - width) / 2
        y: parent.height - height - 32 - window.safeBottom
        width: Math.min(parent.width - 32, message.implicitWidth + 32)
        closePolicy: Popup.CloseOnPressOutside
        onOpened: timer.restart()
        Timer { id: timer; interval: Math.max(4000, message.text.length * 60); onTriggered: toast.close() }
        contentItem: Label { id: message; wrapMode: Text.Wrap; textFormat: Text.PlainText }
    }

    Connections {
        target: App
        function onSignInFailed(message) { 
            let text = qsTr("Could not sign in: %1").arg(message)
            if (/verification failed/i.test(message))
                text += "\n" + qsTr("If the server's certificate is one of its own making, turn off \"Verify the server's certificate\".")
            window.say(text)
        }
    }
}
