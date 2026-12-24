import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// One sync: what went wrong, and each thing it brought in or sent out. A touch shows that.
AppPage {
    id: page
    objectName: "runPage"
    property var run: ({})
    property var rows: []
    title: run.when ?? ""
    function show(what) {
        if (what.libraryId !== App.libraryId)
            App.libraryId = what.libraryId
        if (App.libraryId !== what.libraryId || App.item(what.kind === "annotation" ? what.parent : what.key).key === undefined)
            window.say(qsTr("It is not in the library any more"))
        else if (what.kind === "annotation")
            window.openMark(what.parent, what.key)
        else if (what.kind === "note")
            window.openNote(what.key)
        else if (what.kind === "attachment" || what.kind === "file")
            window.openItem(what.key)
        else
            window.openDetails(what.key)
    }
    TopList {
        id: list
        objectName: "changes"
        anchors.fill: parent
        anchors.topMargin: bar.height
        bottomMargin: 24 + window.safeBottom
        model: page.rows
        header: Item {
            width: list.width
            height: error.visible ? error.height + 18 : 0
            Card {
                id: error
                visible: (page.run.error ?? "") !== ""
                x: Theme.pad + window.safeLeft
                width: parent.width - 2 * Theme.pad - window.safeLeft - window.safeRight
                Text {
                    width: parent.width
                    padding: 16
                    text: page.run.error ?? ""
                    textFormat: Text.PlainText
                    color: Theme.danger
                    font.pixelSize: 15
                    lineHeight: 1.15
                    wrapMode: Text.Wrap
                }
            }
        }
        delegate: T.AbstractButton {
            id: row
            required property var modelData
            required property int index
            objectName: "change"
            readonly property bool leads: !modelData.gone && !["collection", "search", "setting"].includes(modelData.kind)
            width: list.width
            implicitHeight: Math.max(62, words.height + 20)
            enabled: leads
            Accessible.name: modelData.title
            onClicked: page.show(modelData)
            background: Item {
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: 3
                    radius: 14
                    color: Theme.ink
                    opacity: row.down ? 0.06 : 0
                }
                Rectangle { x: 62 + window.safeLeft; y: parent.height - 1; width: parent.width - x; height: 1; color: Theme.line }
            }
            contentItem: Item {
                Rectangle {
                    x: Theme.pad + window.safeLeft
                    anchors.verticalCenter: parent.verticalCenter
                    width: 32
                    height: 32
                    radius: 9
                    readonly property color hue: Theme.kindColor(icon.kind)
                    color: Qt.alpha(hue, Theme.dark ? 0.2 : 0.12)
                    Icon {
                        id: icon
                        readonly property string kind: row.modelData.kind
                        anchors.centerIn: parent
                        name: kind === "collection" ? "folder" : kind === "annotation" ? "highlight" : kind === "setting" ? "settings"
                            : kind === "search" ? "search" : Theme.kindIcon(kind)
                        size: 19
                        color: parent.hue
                    }
                }
                Column {
                    id: words
                    x: Theme.pad + window.safeLeft + 46
                    width: parent.width - x - (arrow.visible ? 40 : 16) - window.safeRight
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 3
                    Text {
                        width: parent.width
                        text: row.modelData.title
                        textFormat: Text.PlainText
                        color: Theme.ink
                        font.pixelSize: Theme.body
                        font.strikeout: row.modelData.gone
                        wrapMode: Text.Wrap
                        maximumLineCount: 2
                        elide: Text.ElideRight
                    }
                    Text {
                        width: parent.width
                        text: (row.modelData.incoming ? "↓ " : "↑ ") + row.modelData.about
                        textFormat: Text.PlainText
                        color: Theme.soft
                        font.pixelSize: 13
                        elide: Text.ElideRight
                    }
                }
                Icon {
                    id: arrow
                    visible: row.leads
                    anchors.right: parent.right
                    anchors.rightMargin: 14 + window.safeRight
                    anchors.verticalCenter: parent.verticalCenter
                    name: "next"
                    size: 18
                    color: Theme.faint
                }
            }
        }
        footer: Text {
            visible: (page.run.more ?? 0) > 0
            width: list.width
            topPadding: 14
            text: visible ? qsTr("and %1 more").arg(page.run.more) : ""
            color: Theme.soft
            font.pixelSize: 13
            horizontalAlignment: Text.AlignHCenter
        }
        T.ScrollIndicator.vertical: Slim {}
    }
    TopBar {
        id: bar
        title: page.title
        subtitle: (page.run.ok ?? true) ? page.run.what ?? "" : page.run.server ?? ""
        raised: list.gone > 4
        onBack: window.leave()
    }
}
