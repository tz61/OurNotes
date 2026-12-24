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
    function accept() { accepted(); close() }
    function reject() { rejected(); close() }

    parent: T.Overlay.overlay
    modal: true
    focus: true
    onAboutToShow: window.popup = dialog
    closePolicy: T.Popup.CloseOnEscape
    width: Math.min(parent.width - 32, 440)
    padding: 20
    implicitHeight: contentItem.implicitHeight + 2 * padding
    x: (parent.width - width) / 2
    // (the keyboard counts to the unsafe area at the bottom)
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
    contentItem: Column {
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
        Row {
            topPadding: 6
            width: parent.width
            spacing: 10
            PillButton {
                width: dialog.only ? parent.width : (parent.width - 10) / 2
                kind: "quiet"
                text: dialog.no
                onClicked: dialog.reject()
            }
            PillButton {
                objectName: "yes"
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
