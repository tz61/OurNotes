import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// An item's tags and the collections it is in: found by a few letters, set with a tap; one
// that is not there yet is made. Or a collection to move it to.
Sheet {
    id: filing
    objectName: "filing"
    required property string key
    property var item: ({ tags: [], collections: [] })
    share: 0.86
    property var first: []  // the item's own as the sheet opened: at the top, where they stay
    readonly property bool ofTags: !moving && tabs.current === 0
    property bool moving: false
    property string from: ""  // moving: out of this one
    function move() {
        moving = true
        from = App.movesFrom(key)
        wanted.clear()
        open()
    }
    function show(collections) {
        moving = false
        tabs.current = collections ? 1 : 0
        first = item.tags
        wanted.clear()
        open()
    }
    list: rows
    onAboutToShow: rows.again()
    onClosed: Qt.inputMethod.hide()

    readonly property string typed: wanted.typed.trim()
    readonly property var all: {
        const has = typed.toLowerCase()
        if (!ofTags) {
            const some = App.collections
            return has === "" ? some : some.filter(c => c.name.toLowerCase().includes(has)).map(c => ({ key: c.key, name: c.name, depth: 0 }))
        }
        const some = App.tags, named = new Set(some.map(t => t.name))
        const own = first.concat(item.tags.filter(t => !named.has(t) && !first.includes(t)))
        return own.map(name => some.find(t => t.name === name) || { name: name, color: "" })
            .concat(some.filter(t => !own.includes(t.name)))
            .filter(t => t.name.toLowerCase().includes(has))
    }
    readonly property bool makes: typed !== "" && !all.some(t => t.name.toLowerCase() === typed.toLowerCase())
    function make() {
        const name = typed
        if (name === "")
            return
        Qt.inputMethod.reset()
        if (!makes) {  // it is there: that one
            const it = all.find(t => t.name.toLowerCase() === name.toLowerCase())
            set(it, true)
        } else if (ofTags) {
            first = [name].concat(first)
            App.setTag(key, name, true)
        } else {
            set({ key: App.newCollection(name) }, true)
        }
        wanted.clear()
        rows.again()
    }
    function has(it) { return ofTags ? item.tags.includes(it.name) : item.collections.some(c => c.key === it.key) }
    function set(it, on) {
        if (moving) {
            close()
            window.moveTo(key, it.key)
        } else if (ofTags)
            App.setTag(key, it.name, on)
        else
            App.setFiled(key, it.key, on)
    }

    Column {
        x: Theme.pad
        width: tabs.width
        height: tabs.height
        visible: filing.moving
        Text {
            objectName: "movingTitle"
            width: parent.width
            text: qsTr("Move to Collection")
            color: Theme.ink
            font.pixelSize: 19
            font.weight: Font.Bold
            elide: Text.ElideRight
        }
        Text {
            width: parent.width
            text: filing.item.title ?? ""
            textFormat: Text.PlainText
            color: Theme.soft
            font.pixelSize: 13
            elide: Text.ElideRight
        }
    }
    Segments {
        id: tabs
        visible: !filing.moving
        objectName: "filingTabs"
        x: Theme.pad
        width: done.x - x - 4
        model: [qsTr("Tags"), qsTr("Collections")]
        onChosen: index => { current = index; wanted.clear(); rows.again() }
    }
    T.AbstractButton {
        id: done
        objectName: "filingDone"
        anchors.right: parent.right
        anchors.verticalCenter: tabs.verticalCenter
        implicitWidth: said.width + 2 * Theme.pad
        implicitHeight: 44
        Accessible.name: said.text
        onClicked: filing.close()
        contentItem: Item {
            Text {
                id: said
                anchors.centerIn: parent
                text: filing.moving ? qsTr("Cancel") : qsTr("Done")
                color: Theme.accent
                opacity: done.down ? 0.5 : 1
                font.pixelSize: Theme.body
                font.weight: Font.DemiBold
            }
        }
    }
    SearchField {
        id: wanted
        objectName: "filingWanted"
        x: Theme.pad
        y: tabs.height + 12
        width: parent.width - 2 * Theme.pad
        hint: filing.ofTags ? qsTr("Find or make a tag") : qsTr("Find or make a collection")
        EnterKey.type: Qt.EnterKeyDone
        onAccepted: filing.make()
    }
    TopList {
        id: rows
        objectName: "filingRows"
        anchors.fill: parent
        anchors.topMargin: wanted.y + wanted.height + 8
        clip: true
        boundsBehavior: Flickable.DragAndOvershootBounds
        bottomMargin: 20 + window.safeBottom
        // (a tag set or taken off comes with all of them anew: the same ones stay where they are)
        property string shown
        function take() {
            const now = JSON.stringify(filing.all)
            if (now === shown)
                return
            const y = contentY
            shown = now
            model = filing.all
            if (!atTop) {
                forceLayout()
                contentY = Math.max(originY - topMargin, Math.min(y, originY + contentHeight - height + bottomMargin))
            }
        }
        Component.onCompleted: take()
        Connections {
            target: filing
            function onAllChanged() { rows.take() }
            function onTypedChanged() { rows.again() }
        }
        header: T.AbstractButton {
            objectName: "filingMake"
            visible: filing.makes
            width: rows.width
            implicitHeight: visible ? 52 : 0
            Accessible.name: words.text
            onClicked: filing.make()
            background: Rectangle { color: Theme.ink; opacity: parent.down ? 0.06 : 0 }
            contentItem: Item {
                Icon { x: 22; anchors.verticalCenter: parent.verticalCenter; name: "plus"; size: 21; color: Theme.accent }
                Text {
                    id: words
                    anchors.fill: parent
                    anchors.leftMargin: 56
                    anchors.rightMargin: 20
                    verticalAlignment: Text.AlignVCenter
                    text: filing.ofTags ? qsTr("New tag \"%1\"").arg(filing.typed) : qsTr("New collection \"%1\"").arg(filing.typed)
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Theme.accent
                    font.pixelSize: Theme.body
                    font.weight: Font.DemiBold
                }
            }
        }
        delegate: T.AbstractButton {
            id: row
            required property var modelData
            readonly property int depth: Math.min(modelData.depth ?? 0, 6)
            readonly property real indent: depth * (rows.width < 360 ? 13 : 18)
            readonly property bool on: filing.has(modelData)
            objectName: "filingRow"
            text: modelData.name
            width: rows.width
            implicitHeight: 50
            Accessible.role: Accessible.CheckBox
            Accessible.name: text
            Accessible.checked: on
            enabled: !filing.moving || modelData.key !== filing.from
            onClicked: filing.set(modelData, !on)
            background: Rectangle { color: Theme.ink; opacity: row.down ? 0.06 : 0 }
            contentItem: Item {
                Rectangle {
                    visible: filing.ofTags && !!row.modelData.color
                    x: 26
                    anchors.verticalCenter: parent.verticalCenter
                    width: 13
                    height: 13
                    radius: 7
                    color: row.modelData.color ? row.modelData.color : "transparent"
                }
                Icon {
                    visible: !filing.ofTags || !row.modelData.color
                    x: 22 + row.indent
                    anchors.verticalCenter: parent.verticalCenter
                    name: filing.ofTags ? "tag" : "folder"
                    size: 21
                    color: row.on ? Theme.accent : Theme.soft
                }
                Name {
                    anchors.fill: parent
                    anchors.leftMargin: 56 + row.indent
                    anchors.rightMargin: 60
                    verticalAlignment: Text.AlignVCenter
                    text: row.text
                    small: 13
                    color: row.enabled ? Theme.ink : Theme.faint
                    font.weight: row.on ? Font.DemiBold : Font.Normal
                }
                Rectangle {
                    visible: row.on || !filing.moving
                    opacity: row.enabled ? 1 : 0.5
                    anchors.right: parent.right
                    anchors.rightMargin: 22
                    anchors.verticalCenter: parent.verticalCenter
                    width: 24
                    height: 24
                    radius: 12
                    color: row.on ? Theme.accent : "transparent"
                    border.width: row.on ? 0 : 1.5
                    border.color: Theme.faint
                    Icon { visible: row.on; anchors.centerIn: parent; name: "check"; size: 16; color: Theme.overAccent }
                }
            }
        }
        Text {
            visible: rows.count === 0 && !filing.makes
            anchors.horizontalCenter: parent.horizontalCenter
            y: 50
            text: filing.ofTags ? qsTr("No tags yet") : qsTr("No collections yet")
            color: Theme.soft
            font.pixelSize: 15
        }
        T.ScrollIndicator.vertical: Slim {}
    }
}
