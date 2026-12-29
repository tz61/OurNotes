import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import OurNotesMobile

// A question in the middle of the screen, above the keyboard, with two answers.
T.Popup {
    id: dialog
    property string title
    property string words
    property string yes: qsTr("OK")
    property string no: qsTr("Cancel")
    property bool danger: false
    property bool ready: true  // to be answered with yes
    property bool only: false  // (`no` alone: what else can be answered is in it)
    default property alias inside: body.data
    signal accepted()
    signal rejected()
    property bool answered: false  // (a second quick tap on an answer is none)
    function accept() {
        if (answered)
            return
        answered = true
        Qt.inputMethod.commit()  // (a word the keyboard still holds)
        accepted()
        leave()
    }
    function reject() {
        if (answered)
            return
        answered = true
        rejected()
        leave()
    }
    // What is written in again after it. It has the focus before the dialog fades out: with
    // nothing to write in meanwhile, a phone's keyboard went down and came up again.
    property Item after: null
    function leave() {
        if (after)
            after.forceActiveFocus()
        close()
    }

    parent: T.Overlay.overlay
    modal: true
    focus: true
    property Item writes: null  // the field that has the keyboard as it opens
    onAboutToShow: { answered = false; window.opens(dialog) }
    // (a menu that it was opened from gives the focus back to the page as it goes)
    onOpened: if (writes && !writes.activeFocus) writes.forceActiveFocus()
    closePolicy: T.Popup.CloseOnEscape
    width: Math.min(parent.width - 32, 440)
    // (the keyboard counts to the unsafe area at the bottom)
    readonly property real room: parent.height - window.safeTop - window.safeBottom - 16
    padding: room < 260 ? 12 : 20
    height: Math.min(contentItem.implicitHeight + 2 * padding, room)
    x: (parent.width - width) / 2
    y: Math.max(window.safeTop + 8, (parent.height - window.safeBottom - height) / 2)
    T.Overlay.modal: Rectangle {
        color: Theme.shade
        Behavior on opacity { NumberAnimation { duration: 160 } }
    }
    background: Item {
        RectangularShadow {
            anchors.fill: parent
            offset.y: 12
            radius: 22
            blur: 48
            color: "#40000000"
        }
        Rectangle { anchors.fill: parent; radius: 22; color: Theme.raised; border.color: Theme.line }
    }
    enter: Transition {
        ParallelAnimation {
            NumberAnimation { property: "scale"; from: 0.94; to: 1; duration: 220; easing.type: Easing.OutCubic }
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 140 }
        }
    }
    exit: Transition { NumberAnimation { property: "opacity"; to: 0; duration: 120 } }
    // On a low screen, or with the keyboard, what is over the answers scrolls
    contentItem: Item {
        implicitHeight: column.height + answers.height + 18
        Flickable {
            id: flick
            objectName: "dialogBody"
            width: parent.width
            height: parent.height - answers.height - 18
            contentHeight: column.height
            interactive: contentHeight > height + 1
            clip: interactive
            boundsBehavior: Flickable.StopAtBounds
            // What is written in stays in sight, its line at least
            function follow() {
                const at = window.activeFocusItem
                if (!dialog.visible || !at || at.cursorRectangle === undefined)
                    return
                const top = at.mapToItem(column, 0, 0).y, r = at.cursorRectangle
                if (top < 0 || top > column.height)
                    return
                const whole = at.height + 8 <= height
                const from = whole ? top - 4 : top + r.y - 4, to = whole ? top + at.height + 4 : top + r.y + r.height + 4
                contentY = Math.max(0, Math.min(Math.max(Math.min(contentY, from), to - height), contentHeight - height))
            }
            onHeightChanged: follow()
            onContentHeightChanged: follow()
            Column {
                id: column
                width: flick.width
                spacing: 12
                Text {
                    width: parent.width
                    text: dialog.title
                    textFormat: Text.PlainText
                    color: Theme.ink
                    font.pixelSize: 19
                    font.weight: Font.Bold
                    wrapMode: Text.Wrap
                }
                Text {
                    width: parent.width
                    visible: text !== ""
                    text: dialog.words
                    textFormat: Text.PlainText
                    color: Theme.soft
                    font.pixelSize: 15
                    lineHeight: 1.15
                    wrapMode: Text.Wrap
                }
                Item {
                    id: body
                    width: parent.width
                    height: childrenRect.height
                    visible: children.length > 0
                }
            }
        }
        Row {  // (touched, they leave the focus where one writes: else the keyboard went down with it)
            id: answers
            width: parent.width
            anchors.bottom: parent.bottom
            spacing: 10
            PillButton {
                objectName: "no"
                focusPolicy: Qt.TabFocus
                width: dialog.only ? parent.width : (parent.width - 10) / 2
                kind: "quiet"
                text: dialog.no
                onClicked: dialog.reject()
            }
            PillButton {
                objectName: "yes"
                focusPolicy: Qt.TabFocus
                visible: !dialog.only
                width: (parent.width - 10) / 2
                kind: dialog.danger ? "danger" : "main"
                text: dialog.yes
                enabled: dialog.ready
                onClicked: dialog.accept()
            }
        }
    }
}
