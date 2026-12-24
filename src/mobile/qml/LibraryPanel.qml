import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// Libraries and collections: beside the items on a tablet, in a drawer on a phone.
Item {
    id: panel
    property real above: window.safeTop
    property bool moves: false  // once one is opened or closed: not as the list comes
    signal chosen()

    // The collections as a tree: what is in one is shown once it is opened. `seen`: those with
    // all above them open; `holds`: those closed over the one looked at.
    readonly property var tree: {
        const open = new Set(App.openCollections), seen = {}, parents = {}, holds = {}
        for (const c of App.collections) {
            parents[c.key] = c.parent
            seen[c.key] = c.parent === "" || (seen[c.parent] === true && open.has(c.parent))
        }
        for (let k = parents[App.collection], n = 0; k && n < 40; k = parents[k], ++n)
            holds[k] = !open.has(k)
        return { open: open, seen: seen, holds: holds }
    }

    component Entry: T.AbstractButton {
        id: entry
        property string icon_
        property bool on: false
        property color hue: Theme.soft
        property real end: 22  // kept free, for a button there
        width: parent ? parent.width : 0
        implicitHeight: 46
        Accessible.name: text
        property int depth: 0
        readonly property real indent: Math.min(entry.depth, 6) * (panel.width < 300 ? 13 : 18)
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
                x: 22 + entry.indent
                anchors.verticalCenter: parent.verticalCenter
                name: entry.icon_
                size: 21
                color: entry.on ? Theme.accent : entry.hue
            }
            Name {
                anchors.fill: parent
                anchors.leftMargin: 54 + entry.indent
                anchors.rightMargin: entry.end
                anchors.bottomMargin: 2
                verticalAlignment: Text.AlignVCenter
                text: entry.text
                color: entry.on ? Theme.accent : Theme.ink
                small: 13
                font.weight: entry.on ? Font.DemiBold : Font.Normal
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
                Name {
                    x: 22
                    room: parent.width - 72
                    width: Math.min(implicitWidth, room)
                    anchors.verticalCenter: parent.verticalCenter
                    text: App.libraryName
                    usual: 22
                    small: 17
                    font.weight: Font.Bold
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
                    on: App.collection === "" && !App.inTrash
                    onClicked: { App.collection = ""; panel.chosen() }
                }
                Entry {
                    objectName: "duplicatesItem"
                    icon_: "copy"
                    text: qsTr("Duplicate Items")
                    onClicked: { panel.chosen(); window.openTool("DuplicatesPage") }
                }
                Entry {
                    objectName: "trashItem"
                    icon_: "trash"
                    text: qsTr("Trash")
                    on: App.inTrash
                    onClicked: { App.inTrash = true; panel.chosen() }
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
            delegate: Item {
                id: branch
                required property var modelData
                readonly property bool seen: panel.tree.seen[modelData.key] === true
                readonly property bool opened: panel.tree.open.has(modelData.key)
                width: list.width
                height: seen ? 46 : 0
                visible: height > 0
                clip: height < 46
                opacity: seen ? 1 : 0
                Behavior on height { enabled: panel.moves; NumberAnimation { duration: 190; easing.type: Easing.OutCubic } }
                Behavior on opacity { enabled: panel.moves; NumberAnimation { duration: 150 } }
                Entry {  // its name: what is in it is listed
                    objectName: "collectionEntry"
                    icon_: "folder"
                    hue: panel.tree.holds[branch.modelData.key] ? Theme.accent : Theme.soft
                    end: branch.modelData.children > 0 ? 66 : 22
                    depth: branch.modelData.depth
                    text: branch.modelData.name
                    on: App.collection === branch.modelData.key
                    onClicked: { App.collection = branch.modelData.key; panel.chosen() }
                }
                T.AbstractButton {  // at the other end, a button of its own: the collections in it
                    id: opener
                    objectName: "opener"
                    visible: branch.modelData.children > 0
                    anchors.right: parent.right
                    width: 60
                    height: 46
                    Accessible.name: branch.opened ? qsTr("Close %1").arg(branch.modelData.name) : qsTr("Collections in %1").arg(branch.modelData.name)
                    onClicked: { panel.moves = true; App.openCollection(branch.modelData.key, !branch.opened) }
                    background: Item {
                        Rectangle {
                            x: 8
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.verticalCenterOffset: -1
                            width: 36
                            height: 32
                            radius: 10
                            color: opener.down ? Theme.tint : Theme.fill
                            border.color: Theme.line
                        }
                    }
                    contentItem: Item {
                        Icon {
                            x: 17
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.verticalCenterOffset: -1
                            name: "next"
                            size: 18
                            color: opener.down || panel.tree.holds[branch.modelData.key] ? Theme.accent : Theme.soft
                            rotation: branch.opened ? 90 : 0
                            Behavior on rotation { enabled: panel.moves; NumberAnimation { duration: 190; easing.type: Easing.OutCubic } }
                        }
                    }
                }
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
