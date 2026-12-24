import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// A line of one's own, with an icon that says what for.
T.TextField {
    id: field
    Component.onCompleted: App.letScroll(this)
    property string icon_: ""
    property bool secret: false  // hidden, with an eye to show it
    property bool shown: false
    width: parent ? parent.width : 0
    implicitHeight: 52
    leftPadding: icon_ === "" ? 16 : 48
    rightPadding: secret ? 48 : 16
    verticalAlignment: TextInput.AlignVCenter
    font.pixelSize: Theme.body
    color: Theme.ink
    selectionColor: Theme.accent
    selectedTextColor: Theme.overAccent
    placeholderTextColor: Theme.faint
    echoMode: secret && !shown ? TextInput.Password : TextInput.Normal
    Accessible.name: placeholderText
    background: Rectangle {
        radius: 14
        color: Theme.surface
        border.width: field.activeFocus ? 2 : 1
        border.color: field.activeFocus ? Theme.accent : Theme.line
    }
    Text {
        x: field.leftPadding
        width: field.width - field.leftPadding - field.rightPadding
        anchors.verticalCenter: parent.verticalCenter
        visible: field.text === "" && field.preeditText === ""
        text: field.placeholderText
        textFormat: Text.PlainText
        color: Theme.faint
        font: field.font
        elide: Text.ElideRight
    }
    Icon {
        x: 14
        anchors.verticalCenter: parent.verticalCenter
        name: field.icon_
        size: 22
        color: field.activeFocus ? Theme.accent : Theme.faint
    }
    IconButton {
        anchors.right: parent.right
        anchors.rightMargin: 4
        anchors.verticalCenter: parent.verticalCenter
        visible: field.secret
        name: field.shown ? "eye-off" : "eye"
        label: field.shown ? qsTr("Hide") : qsTr("Show")
        color: Theme.faint
        iconSize: 22
        onClicked: field.shown = !field.shown
    }
}
