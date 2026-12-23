import QtQuick
import QtQuick.Controls.Material
import OurNotesMobile

// A rounded field to search in: a magnifier, a hint while it is empty, and a cross that
// empties it. (Material's own hint moves up when the field is used, where a bar has no
// room for it: it was over the text.)
TextField {
    id: field
    property string hint
    // with the word a phone's keyboard still holds (underlined): `text` has it only once a
    // space or the like ends it
    readonly property string typed: text.slice(0, cursorPosition) + preeditText + text.slice(cursorPosition)
    readonly property bool dark: Material.theme === Material.Dark

    implicitHeight: 40
    leftPadding: 40
    rightPadding: clear.visible ? 40 : 16
    topPadding: 0
    bottomPadding: 0
    verticalAlignment: TextInput.AlignVCenter
    font.pixelSize: 16
    inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
    EnterKey.type: Qt.EnterKeySearch
    Accessible.name: hint

    background: Rectangle {
        radius: height / 2
        color: field.dark ? "#3b3a41" : "#ffffff"
        border.width: field.activeFocus ? 2 : 1
        border.color: field.activeFocus ? field.Material.accentColor : field.dark ? "#4a4951" : "#d3d8e2"
    }

    Image {
        x: 12
        anchors.verticalCenter: parent.verticalCenter
        width: 20
        height: 20
        sourceSize: Qt.size(Math.round(20 * Screen.devicePixelRatio), Math.round(20 * Screen.devicePixelRatio))
        source: "image://icon/search/" + App.theme
        opacity: 0.65
    }
    Label {
        objectName: "hint"
        anchors.fill: parent
        anchors.leftMargin: field.leftPadding
        anchors.rightMargin: 16
        verticalAlignment: Text.AlignVCenter
        visible: field.typed === ""
        text: field.hint
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font: field.font
        opacity: 0.55
    }
    IconButton {
        id: clear
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: 40
        height: 40
        name: "close"
        label: qsTr("Clear")
        visible: field.typed !== ""
        onClicked: {
            Qt.inputMethod.reset()
            field.clear()
        }
    }
}
