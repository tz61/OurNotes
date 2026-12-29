import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// Text of one's own: a comment, a text box, a note on the page.
AskDialog {
    id: dialog
    property alias text: area.text
    writes: area
    property string hint
    property var done: null
    yes: qsTr("Done")

    function ask(title, text, hint, done) {
        dialog.title = title
        area.text = text
        dialog.hint = hint
        dialog.done = done
        area.focus = true  // (at once with the dialog: the keyboard stays, see AskDialog)
        open()
        area.forceActiveFocus()
        area.cursorPosition = area.length
    }
    onAccepted: {
        Qt.inputMethod.commit()  // (a word the keyboard still holds)
        if (done)
            done(area.text)
    }

    Rectangle {
        width: parent.width
        height: Math.min(200, Math.max(104, area.contentHeight + 26))
        radius: 14
        color: Theme.sheet
        border.width: area.activeFocus ? 2 : 1
        border.color: area.activeFocus ? Theme.accent : Theme.line
        Flickable {
            id: flick
            anchors.fill: parent
            anchors.margins: 2
            clip: true
            contentHeight: area.height
            boundsBehavior: Flickable.StopAtBounds
            function follow(r) {
                if (r.y < contentY + 8)
                    contentY = Math.max(0, r.y - 8)
                else if (r.y + r.height > contentY + height - 8)
                    contentY = r.y + r.height + 8 - height
            }
            TextEdit {
                id: area
                Component.onCompleted: App.letScroll(this)
                objectName: "dialogText"
                width: flick.width
                height: Math.max(flick.height, contentHeight + 22)
                leftPadding: 14
                rightPadding: 14
                topPadding: 11
                bottomPadding: 11
                wrapMode: TextEdit.Wrap
                textFormat: TextEdit.PlainText
                color: Theme.ink
                selectionColor: Theme.accent
                selectedTextColor: Theme.overAccent
                font.pixelSize: Theme.body
                onCursorRectangleChanged: flick.follow(cursorRectangle)
                Accessible.name: dialog.hint
                Text {
                    x: 14
                    y: 11
                    width: parent.width - 28
                    visible: area.length === 0 && area.preeditText === ""
                    text: dialog.hint
                    textFormat: Text.PlainText
                    color: Theme.faint
                    font: area.font
                    elide: Text.ElideRight
                }
            }
        }
    }
}
