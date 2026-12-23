import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import OurNotesMobile

// Libraries and collections: beside the items on a tablet, in a drawer on a phone.
Item {
    id: panel
    property real above: 0  // under the system's bar, in a drawer
    signal chosen()

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: panel.above
        anchors.bottomMargin: window.safeBottom
        anchors.leftMargin: window.safeLeft
        spacing: 0
        ComboBox {
            id: libraries
            objectName: "libraries"
            Layout.fillWidth: true
            Layout.margins: 12
            model: App.libraries
            textRole: "name"
            valueRole: "id"
            visible: count > 1
            currentIndex: App.libraries.findIndex(l => l.id === App.libraryId)
            onActivated: App.libraryId = currentValue
        }
        Label {
            Layout.fillWidth: true
            Layout.margins: 16
            visible: !libraries.visible
            text: App.libraryName
            textFormat: Text.PlainText
            font.pixelSize: 18
            font.bold: true
            elide: Text.ElideRight
        }
        ListView {
            maximumFlickVelocity: 8000  // (iOS: 2500 without it)
            id: list
            objectName: "collections"
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: [{ key: "", name: qsTr("All Items"), depth: 0 }].concat(App.collections)
            boundsBehavior: Flickable.StopAtBounds
            delegate: ItemDelegate {
                required property var modelData
                width: list.width
                height: 46
                leftPadding: 16 + modelData.depth * 18
                highlighted: App.collection === modelData.key
                onClicked: {
                    App.collection = modelData.key
                    panel.chosen()
                }
                contentItem: RowLayout {
                    spacing: 10
                    Image {
                        source: "image://icon/" + (modelData.key === "" ? "library/" : "folder/") + App.theme
                        sourceSize: Qt.size(48, 48)
                        Layout.preferredWidth: 20
                        Layout.preferredHeight: 20
                    }
                    Label {
                        Layout.fillWidth: true
                        text: modelData.name
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                    }
                }
            }
            ScrollIndicator.vertical: ScrollIndicator {}
        }
    }
}
