import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// Libraries and collections: beside the items on a tablet, in a drawer on a phone.
Item {
    id: panel
    property real above: window.safeTop
    signal chosen()

    component Entry: T.AbstractButton {
        id: entry
        property string icon_
        property bool on: false
        property color hue: Theme.soft
        width: parent ? parent.width : 0
        implicitHeight: 46
        Accessible.name: text
        property int depth: 0
        background: Rectangle {
            x: 10
            width: parent.width - 20
            height: parent.height - 2
            radius: 12
            color: entry.on ? Theme.tint : Theme.ink
            opacity: entry.on ? 1 : entry.down ? 0.06 : 0
        }
        contentItem: Item {
            Icon {
                x: 22 + Math.min(entry.depth, 6) * 18
                anchors.verticalCenter: parent.verticalCenter
                name: entry.icon_
                size: 21
                color: entry.on ? Theme.accent : entry.hue
            }
            Text {
                anchors.fill: parent
                anchors.leftMargin: 54 + Math.min(entry.depth, 6) * 18
                anchors.rightMargin: 22
                verticalAlignment: Text.AlignVCenter
                text: entry.text
                textFormat: Text.PlainText
                color: entry.on ? Theme.accent : Theme.ink
                font.pixelSize: Theme.body
                font.weight: entry.on ? Font.DemiBold : Font.Normal
                elide: Text.ElideRight
            }
        }
    }

    Item {
        anchors.fill: parent
        anchors.topMargin: panel.above
        anchors.bottomMargin: window.safeBottom
        anchors.leftMargin: window.safeLeft

        T.AbstractButton {
            id: head
            objectName: "libraries"
            readonly property bool several: App.libraries.length > 1
            width: parent.width
            height: 64
            enabled: several
            Accessible.name: App.libraryName
            onClicked: libraries.open()
            contentItem: Item {
                Text {
                    x: 22
                    width: Math.min(implicitWidth, parent.width - 72)
                    anchors.verticalCenter: parent.verticalCenter
                    text: App.libraryName
                    textFormat: Text.PlainText
                    color: Theme.ink
                    font.pixelSize: 22
                    font.weight: Font.Bold
                    elide: Text.ElideRight
                    Icon {
                        visible: head.several
                        x: parent.width + 6
                        anchors.verticalCenter: parent.verticalCenter
                        name: "down"
                        size: 18
                        color: Theme.soft
                    }
                }
            }
            PopMenu {
                id: libraries
                x: 16
                y: 56
                transformOrigin: T.Popup.TopLeft
                most: panel.width - 32
                Repeater {
                    model: App.libraries
                    MenuRow {
                        required property var modelData
                        menu: libraries
                        text: modelData.name
                        chosen: modelData.id === App.libraryId
                        icon_: "library"
                        onClicked: App.libraryId = modelData.id
                    }
                }
            }
        }
        TopList {
            id: list
            objectName: "collections"
            anchors.fill: parent
            anchors.topMargin: head.height
            anchors.bottomMargin: foot.height
            clip: true
            model: App.collections
            boundsBehavior: Flickable.StopAtBounds
            header: Column {
                width: list.width
                Entry {
                    icon_: "library"
                    text: qsTr("All Items")
                    on: App.collection === ""
                    onClicked: { App.collection = ""; panel.chosen() }
                }
                Text {
                    visible: list.count > 0
                    leftPadding: 22
                    topPadding: 16
                    bottomPadding: 8
                    text: qsTr("Collections")
                    color: Theme.soft
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
            }
            footer: Column {
                id: tags
                readonly property var all: App.tags
                property bool more: false
                width: list.width
                visible: all.length > 0
                Text {
                    leftPadding: 22
                    topPadding: 20
                    bottomPadding: 10
                    text: qsTr("Tags")
                    color: Theme.soft
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                }
                Flow {
                    x: 20
                    width: parent.width - 40
                    spacing: 8
                    Repeater {
                        model: tags.more ? tags.all : tags.all.slice(0, 24)
                        Chip {
                            required property var modelData
                            objectName: "tagChip"
                            width: Math.min(implicitWidth, tags.width - 40)
                            text: modelData.name
                            hue: modelData.color
                            on: App.tagged.includes(modelData.name)
                            onClicked: App.tagged = on ? App.tagged.filter(t => t !== text) : App.tagged.concat([text])
                        }
                    }
                    Chip {
                        visible: !tags.more && tags.all.length > 24
                        text: qsTr("%1 more…").arg(tags.all.length - 24)
                        onClicked: tags.more = true
                    }
                }
                Item { width: 1; height: 16 }
            }
            delegate: Entry {
                required property var modelData
                icon_: "folder"
                width: list.width
                depth: modelData.depth
                text: modelData.name
                on: App.collection === modelData.key
                onClicked: { App.collection = modelData.key; panel.chosen() }
            }
        }
        Item {
            id: foot
            anchors.bottom: parent.bottom
            width: parent.width
            height: 104
            Rectangle { width: parent.width; height: 1; color: Theme.line }
            Entry {
                objectName: "toolsItem"
                y: 7
                icon_: "tools"
                text: qsTr("Tools")
                onClicked: { panel.chosen(); window.openTools() }
            }
            Entry {
                objectName: "settingsItem"
                y: 53
                icon_: "settings"
                text: qsTr("Settings")
                onClicked: { panel.chosen(); window.openSettings() }
            }
        }
    }
}
