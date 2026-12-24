import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import OurNotesMobile

AppPage {
    id: page
    objectName: "itemPage"
    required property string key
    property var item: ({ files: [], notes: [], tags: [], collections: [], fields: [] })
    readonly property string address: item.doi ? "https://doi.org/" + item.doi : /^https?:/.test(item.url ?? "") ? item.url : ""
    function load() {
        const it = App.item(key)
        if (it.key === undefined || it.trashed)
            window.gone(page)
        else
            item = it
    }
    Component.onCompleted: load()
    Connections {
        target: App
        function onRevisionChanged() { page.load() }
        function onFileReady() { page.load() }
    }

    Flickable {
        id: flick
        maximumFlickVelocity: 8000  // (iOS: 2500 without it)
        anchors.fill: parent
        topMargin: bar.height
        property real above: topMargin  // (it changes as the device is turned: the top stays in sight)
        onTopMarginChanged: { if (contentY <= 2 - above) contentY = -topMargin; above = topMargin }
        contentHeight: column.height + 40 + window.safeBottom
        readonly property real gone: contentY + topMargin
        Column {
            id: column
            x: Math.max(Theme.pad + window.safeLeft, (page.width - width) / 2)
            y: 6
            width: Math.min(page.width - 2 * Theme.pad - window.safeLeft - window.safeRight, 760)
            spacing: 22

            Row {  // what it is
                width: parent.width
                spacing: 16
                Item {
                    id: face
                    visible: page.item.kind !== "note"
                    width: visible ? 92 : 0
                    height: 122
                    RectangularShadow {
                        visible: cover.shown
                        anchors.fill: parent
                        offset.y: 5
                        blur: 18
                        radius: 3
                        color: Theme.dark ? "#70000000" : "#30101828"
                    }
                    Cover {
                        id: cover
                        anchors.fill: parent
                        source: page.item.cover ?? ""
                        kind: page.item.kind ?? "file"
                    }
                    TapHandler { enabled: (page.item.pdf ?? "") !== ""; onTapped: window.openPdf(page.item.pdf) }
                }
                Column {
                    id: words
                    width: parent.width - (face.visible ? face.width + 16 : 0)
                    spacing: 6
                    Text {
                        width: parent.width
                        text: page.item.type ?? ""
                        textFormat: Text.PlainText
                        color: Theme.kindColor(page.item.kind)
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                    }
                    Text {
                        objectName: "itemTitle"
                        width: parent.width
                        text: page.item.title ?? ""
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: Theme.ink
                        font.pixelSize: Theme.title
                        font.weight: Font.Bold
                        lineHeight: 1.08
                    }
                    Text {
                        width: parent.width
                        visible: text !== ""
                        text: page.item.creators ?? ""
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        maximumLineCount: page.allAuthors ? 1000 : 3
                        elide: Text.ElideRight
                        color: Theme.ink
                        font.pixelSize: 15
                        TapHandler { onTapped: page.allAuthors = true }
                    }
                    Text {
                        width: parent.width
                        visible: text !== ""
                        text: [page.item.publication, page.item.date].filter(s => s).join(" · ")
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: Theme.soft
                        font.pixelSize: Theme.small
                    }
                }
            }

            Row {  // what to do with it
                visible: read.visible || web.visible
                width: parent.width
                spacing: 10
                PillButton {
                    id: read
                    objectName: "readButton"
                    visible: (page.item.pdf ?? "") !== ""
                    width: web.visible ? (parent.width - 10) / 2 : parent.width
                    icon_: "book"
                    text: qsTr("Read")
                    onClicked: window.openPdf(page.item.pdf)
                }
                PillButton {
                    id: web
                    visible: page.address !== ""
                    width: read.visible ? (parent.width - 10) / 2 : parent.width
                    kind: "quiet"
                    icon_: "external"
                    text: qsTr("Web Page")
                    onClicked: Qt.openUrlExternally(page.address)
                }
            }

            Card {
                title: qsTr("Notes")
                visible: page.item.notes.length > 0 || adds.visible
                Repeater {
                    model: page.item.notes
                    CardRow {
                        required property var modelData
                        required property int index
                        line: index > 0
                        icon_: "note"
                        iconColor: Theme.kindColor("note")
                        text: modelData.title
                        leads: true
                        onClicked: window.openNote(modelData.key)
                    }
                }
                CardRow {
                    id: adds
                    objectName: "addNote"
                    visible: App.editable && page.item.kind !== "note" && page.item.kind !== "attachment"
                    line: page.item.notes.length > 0
                    icon_: "plus"
                    iconColor: Theme.accent
                    text: qsTr("Add a Note")
                    onClicked: window.newNote(page.key)
                }
            }
            Card {
                title: qsTr("Files")
                visible: page.item.files.length > 0
                Repeater {
                    model: page.item.files
                    CardRow {
                        required property var modelData
                        required property int index
                        readonly property string kind: modelData.pdf ? "pdf" : modelData.url !== "" ? "link" : "file"
                        line: index > 0
                        icon_: Theme.kindIcon(kind)
                        iconColor: Theme.kindColor(kind)
                        text: modelData.title
                        subtitle: modelData.pdf ? modelData.here ? "" : qsTr("On the server: comes when it is opened")
                            : modelData.url !== "" ? modelData.url : qsTr("Opens on a computer")
                        leads: enabled
                        enabled: modelData.pdf || /^https?:/.test(modelData.url)
                        onClicked: modelData.pdf ? window.openPdf(modelData.key) : Qt.openUrlExternally(modelData.url)
                    }
                }
            }
            Card {
                title: qsTr("Abstract")
                visible: (page.item.abstract ?? "") !== ""
                T.AbstractButton {
                    id: abstract_
                    property bool all: false
                    width: parent ? parent.width : 0
                    implicitHeight: body.height + 28 + (more.visible ? 24 : 0)
                    onClicked: all = !all
                    contentItem: Item {
                        Text {
                            id: body
                            x: 16
                            y: 14
                            width: parent.width - 32
                            text: page.item.abstract ?? ""
                            textFormat: Text.PlainText
                            wrapMode: Text.Wrap
                            maximumLineCount: abstract_.all ? 10000 : 6
                            elide: Text.ElideRight
                            color: Theme.ink
                            font.pixelSize: 15
                            lineHeight: 1.25
                        }
                        Text {
                            id: more
                            visible: body.truncated || abstract_.all
                            x: 16
                            y: body.y + body.height + 6
                            text: abstract_.all ? qsTr("Less") : qsTr("More")
                            color: Theme.accent
                            font.pixelSize: Theme.small
                            font.weight: Font.DemiBold
                        }
                    }
                }
            }
            Chips {
                title: qsTr("Tags")
                visible: page.item.tags.length > 0 || page.files
                Repeater {
                    model: page.item.tags
                    Chip {
                        required property string modelData
                        objectName: "tag"
                        width: Math.min(implicitWidth, column.width)
                        text: modelData
                        hue: (App.tags.find(t => t.name === modelData) || { color: "" }).color
                        onClicked: window.showTag(modelData)
                    }
                }
                Chip {
                    objectName: "addTag"
                    visible: page.files
                    acts: true
                    icon_: page.item.tags.length > 0 ? "pen" : "plus"
                    text: page.item.tags.length > 0 ? qsTr("Edit") : qsTr("Add a Tag")
                    onClicked: filing.show(false)
                }
            }
            Chips {
                title: qsTr("Collections")
                visible: page.item.collections.length > 0 || page.files
                Repeater {
                    model: page.item.collections
                    Chip {
                        required property var modelData
                        objectName: "collection"
                        width: Math.min(implicitWidth, column.width)
                        icon_: "folder"
                        text: modelData.name
                        onClicked: window.showCollection(modelData.key)
                    }
                }
                Chip {
                    objectName: "addCollection"
                    visible: page.files
                    acts: true
                    icon_: page.item.collections.length > 0 ? "pen" : "plus"
                    text: page.item.collections.length > 0 ? qsTr("Edit") : qsTr("Add to a Collection")
                    onClicked: filing.show(true)
                }
            }
            Card {
                title: qsTr("Details")
                visible: page.item.fields.length > 0 || page.address !== ""
                Repeater {
                    model: page.item.fields.concat(page.item.doi ? [{ name: "DOI", value: page.item.doi }] : [])
                    Item {
                        required property var modelData
                        required property int index
                        width: column.width
                        height: value.height + 24
                        Rectangle { visible: parent.index > 0; x: 16; width: parent.width - 16; height: 1; color: Theme.line }
                        Text {
                            x: 16
                            y: 12
                            width: 108
                            text: parent.modelData.name
                            textFormat: Text.PlainText
                            color: Theme.soft
                            font.pixelSize: Theme.small
                            wrapMode: Text.Wrap
                        }
                        Text {
                            id: value
                            x: 130
                            y: 12
                            width: parent.width - 146
                            text: parent.modelData.value
                            textFormat: Text.PlainText
                            color: Theme.ink
                            font.pixelSize: Theme.small
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }
        }
        T.ScrollIndicator.vertical: Slim {}
    }
    property bool allAuthors: false
    // its tags and collections can be changed here
    readonly property bool files: App.editable && page.item.key !== undefined && !page.item.child
    FilingSheet { id: filing; key: page.key; item: page.item }

    component Chips: Column {
        property string title
        default property alias chips: flow.data
        width: column.width
        Text {
            leftPadding: 4
            bottomPadding: 8
            text: parent.title
            color: Theme.soft
            font.pixelSize: 13
            font.weight: Font.DemiBold
        }
        Flow {
            id: flow
            width: parent.width
            spacing: 8
        }
    }

    TopBar {
        id: bar
        title: page.item.title ?? ""
        titleShown: Math.max(0, Math.min(1, (flick.gone - 40) / 24))
        raised: flick.gone > 4
        onBack: window.leave()
        IconButton {
            objectName: "itemMenu"
            visible: page.item.kind !== "note" && page.item.kind !== "attachment"
            name: "more"
            label: qsTr("More")
            onClicked: menu.open()
            PopMenu {
                id: menu
                x: parent.width - width - 4
                y: parent.height + 2
                MenuRow {
                    menu: menu
                    icon_: "quote"
                    text: qsTr("Copy Reference")
                    onClicked: if (App.copyReference(page.key)) window.say(qsTr("Reference copied"))
                }
                MenuRow {
                    menu: menu
                    visible: page.address !== ""
                    icon_: "link"
                    text: qsTr("Copy Link")
                    onClicked: { App.copy(page.address); window.say(qsTr("Link copied")) }
                }
                MenuRow {
                    objectName: "itemTrash"
                    menu: menu
                    visible: App.editable
                    icon_: "trash"
                    danger: true
                    text: qsTr("Move to Trash")
                    onClicked: window.trash(page.key)
                }
            }
        }
    }
}
