import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// A field to search in: a magnifier, a hint while it is empty, and a cross that empties it.
T.TextField {
    id: field
    Component.onCompleted: App.letScroll(this)
    property string hint
    // with the word a phone's keyboard still holds (underlined): `text` has it only once a
    // space or the like ends it
    readonly property string typed: text.slice(0, cursorPosition) + preeditText + text.slice(cursorPosition)
    property color ground: Theme.fill

    implicitHeight: 42
    leftPadding: 40
    rightPadding: clear.visible ? 40 : 14
    verticalAlignment: TextInput.AlignVCenter
    font.pixelSize: Theme.body
    color: Theme.ink
    selectionColor: Theme.accent
    selectedTextColor: Theme.overAccent
    inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
    EnterKey.type: Qt.EnterKeySearch
    Accessible.name: hint

    background: Rectangle {
        radius: 12
        color: field.ground
    }
    Icon {
        x: 11
        anchors.verticalCenter: parent.verticalCenter
        name: "search"
        size: 20
        color: Theme.soft
    }
    Text {
        objectName: "hint"
        anchors.fill: parent
        anchors.leftMargin: field.leftPadding
        anchors.rightMargin: 14
        verticalAlignment: Text.AlignVCenter
        visible: field.typed === ""
        text: field.hint
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font: field.font
        color: Theme.soft
    }
    IconButton {
        id: clear
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: 40
        name: "close"
        iconSize: 18
        color: Theme.soft
        label: qsTr("Clear")
        visible: field.typed !== ""
        onClicked: {
            Qt.inputMethod.reset()
            field.clear()
        }
    }
}
