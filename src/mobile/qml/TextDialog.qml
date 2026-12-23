import QtQuick
import QtQuick.Controls.Material

// Text of one's own: a comment, a text box, a note on the page.
Dialog {
    id: dialog
    property alias text: area.text
    property alias hint: area.placeholderText
    property var done: null

    function ask(title, text, hint, done) {
        dialog.title = title
        area.text = text
        area.placeholderText = hint
        dialog.done = done
        open()
        area.forceActiveFocus()
        area.cursorPosition = area.length
    }

    parent: Overlay.overlay
    modal: true
    focus: true
    onAboutToShow: window.popup = dialog
    width: Math.min(parent.width - 32, 520)
    x: (parent.width - width) / 2
    // above the keyboard (it counts to the unsafe area at the bottom)
    y: Math.max(window.safeTop + 8, (parent.height - window.safeBottom - height) / 2)
    standardButtons: Dialog.Ok | Dialog.Cancel
    onAccepted: if (done) done(area.text)
    contentItem: ScrollView {
        implicitHeight: Math.min(220, Math.max(96, area.implicitHeight))
        TextArea {
            id: area
            objectName: "dialogText"
            wrapMode: TextArea.Wrap
        }
    }
}
