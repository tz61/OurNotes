import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// The document's contents, its pages, and what was marked in it, to go to.
Sheet {
    id: lists
    objectName: "lists"
    required property Reader pdf
    property int page: 0    // read now
    property real place: 0  // and what is there, in the document
    signal goTo(real y)
    signal choose(string key, real y)
    property bool filled: false
    // Where the page has room beside it, it is not in the page's way: that is not dimmed, and one
    // goes from part to part with it open
    readonly property bool stays: side && window.width >= 1000
    dim: !stays
    function leave() { if (!stays) close() }
    list: [outline, small, annotations][tabs.current]
    onAboutToShow: {
        if (!filled) {
            filled = true
            outline.model = pdf.outline()
            tabs.current = outline.count > 0 ? 0 : 1
        }
        outline.find()
        Qt.callLater(small.toPage)
    }
    Connections {
        target: lists.pdf
        function onOpened() { lists.filled = false }
    }

    Segments {
        id: tabs
        objectName: "tabs"
        x: Theme.pad
        width: parent.width - 2 * Theme.pad
        model: [qsTr("Contents"), qsTr("Pages"), qsTr("Annotations")]
        onChosen: index => current = index
    }
    ListView {
        id: outline
        objectName: "outline"
        maximumFlickVelocity: 8000  // (iOS: 2500 without it)
        anchors.fill: parent
        anchors.topMargin: tabs.height + 10
        bottomMargin: window.safeBottom + 12
        visible: tabs.current === 0
        clip: true
        property int now: -1  // the part that is read
        function find() {
            let at = -1
            for (let i = 0; i < count; ++i)
                if (model[i].y <= lists.place && (at < 0 || model[i].y >= model[at].y))
                    at = i
            now = at
            if (at >= 0)
                Qt.callLater(() => positionViewAtIndex(at, ListView.Center))
        }
        delegate: T.AbstractButton {
            id: entry
            required property var modelData
            required property int index
            readonly property bool now: index === outline.now
            width: outline.width
            implicitHeight: Math.max(46, name.implicitHeight + 24)
            Accessible.name: modelData.title
            onClicked: { lists.leave(); lists.goTo(modelData.y) }
            background: Rectangle {
                x: 8
                width: parent.width - 16
                height: parent.height
                radius: 12
                color: entry.now ? Theme.tint : Theme.ink
                opacity: entry.now ? 1 : entry.down ? 0.06 : 0
            }
            contentItem: Item {
                Text {
                    id: name
                    x: 20 + entry.modelData.depth * 16
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - 70
                    text: entry.modelData.title
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: entry.now ? Theme.accent : Theme.ink
                    font.pixelSize: entry.modelData.depth === 0 ? Theme.body : 15
                    font.weight: entry.modelData.depth === 0 ? Font.Medium : Font.Normal
                }
                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 20
                    anchors.verticalCenter: parent.verticalCenter
                    text: entry.modelData.page
                    textFormat: Text.PlainText
                    color: entry.now ? Theme.accent : Theme.soft
                    font.pixelSize: Theme.small
                }
            }
        }
        Nothing { visible: outline.visible && outline.count === 0; name: "contents"; text: qsTr("This PDF has no table of contents.") }
        T.ScrollIndicator.vertical: Slim {}
    }
    GridView {
        id: small
        objectName: "smallPages"
        readonly property int across: Math.max(3, Math.floor(width / 130))
        readonly property real cell: Math.floor(width / across)
        readonly property int firstShown: Math.max(0, Math.floor((contentY - originY) / cellHeight) * across)
        readonly property int lastShown: firstShown + (Math.ceil(height / cellHeight) + 1) * across - 1
        function toPage() { if (visible) positionViewAtIndex(lists.page, GridView.Center) }
        function ask() {
            if (visible && lists.pdf.ready)
                lists.pdf.showSmall(firstShown, lastShown, Math.round((cell - 20) * Screen.devicePixelRatio))
        }
        onFirstShownChanged: ask()
        onLastShownChanged: ask()
        onCellChanged: ask()
        onVisibleChanged: { if (!visible && lists.pdf) lists.pdf.hideSmall(); toPage(); ask() }
        Connections {
            target: lists.pdf
            function onDarkChanged() { small.ask() }
        }
        maximumFlickVelocity: 8000  // (iOS: 2500 without it)
        anchors.fill: parent
        anchors.topMargin: tabs.height + 14
        anchors.leftMargin: 10
        anchors.rightMargin: 10
        bottomMargin: window.safeBottom + 12
        visible: lists.visible && tabs.current === 1
        clip: true
        cellWidth: cell
        cellHeight: (cell - 20) * 1.36 + 34
        model: lists.pdf.pageCount
        delegate: T.AbstractButton {
            id: leaf
            required property int index
            readonly property rect place: lists.pdf.pagePlace(index)
            readonly property real part: Math.min((small.cell - 20) / place.width, (height - 34) / place.height)
            readonly property bool now: index === lists.page
            width: small.cellWidth
            height: small.cellHeight
            Accessible.name: qsTr("Page %1").arg(label.text)
            onClicked: { lists.leave(); lists.goTo(place.y) }
            contentItem: Item {
                Rectangle {
                    anchors.fill: sheetOf
                    anchors.margins: leaf.now ? -3 : -1
                    radius: leaf.now ? 4 : 2
                    color: leaf.now ? Theme.accent : Theme.line
                }
                PageItem {
                    id: sheetOf
                    x: (parent.width - width) / 2
                    y: 4 + (leaf.height - 34 - height) / 2
                    width: leaf.place.width * leaf.part
                    height: leaf.place.height * leaf.part
                    small: true
                    reader: lists.pdf
                    page: leaf.index
                    opacity: leaf.down ? 0.7 : 1
                }
                Text {
                    id: label
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: leaf.height - 24
                    text: lists.pdf.pageLabel(leaf.index)
                    textFormat: Text.PlainText
                    color: leaf.now ? Theme.accent : Theme.soft
                    font.pixelSize: Theme.tiny
                    font.weight: leaf.now ? Font.Bold : Font.Medium
                }
            }
        }
        T.ScrollIndicator.vertical: Slim {}
    }
    ListView {
        id: annotations
        objectName: "annotations"
        maximumFlickVelocity: 8000  // (iOS: 2500 without it)
        anchors.fill: parent
        anchors.topMargin: tabs.height + 14
        anchors.leftMargin: Theme.pad
        anchors.rightMargin: Theme.pad
        bottomMargin: window.safeBottom + 12
        visible: tabs.current === 2
        clip: true
        spacing: 8
        model: lists.visible ? lists.pdf.annotations : []
        // It opens at what is marked where one reads
        onVisibleChanged: if (visible) Qt.callLater(find)
        function find() {
            let at = -1
            for (let i = 0; i < model.length && at < 0; ++i)
                if (model[i].y >= lists.place - 40)
                    at = i
            if (count > 0)
                positionViewAtIndex(at < 0 ? count - 1 : at, ListView.Beginning)
        }
        delegate: T.AbstractButton {
            id: mark
            required property var modelData
            width: annotations.width
            implicitHeight: inside.height + 24
            Accessible.name: words.text
            onClicked: { lists.leave(); lists.choose(modelData.key, modelData.y) }
            background: Rectangle {
                radius: 14
                color: Theme.raised
                Rectangle { anchors.fill: parent; radius: 14; color: Theme.ink; opacity: mark.down ? 0.06 : 0 }
                Rectangle { x: 12; y: 13; width: 4; height: parent.height - 26; radius: 2; color: mark.modelData.color }
            }
            contentItem: Item {
                Column {
                    id: inside
                    x: 28
                    y: 12
                    width: parent.width - 42
                    spacing: 6
                    Item {
                        width: parent.width
                        height: kind.height
                        Text {
                            id: kind
                            text: mark.modelData.type === "ink" ? qsTr("Drawing") : mark.modelData.type === "highlight" ? qsTr("Highlight")
                                : mark.modelData.type === "underline" ? qsTr("Underline") : mark.modelData.type === "text" ? qsTr("Text")
                                : mark.modelData.picture ? qsTr("Picture") : mark.modelData.type === "image" ? qsTr("Area") : qsTr("Note")
                            color: Theme.soft
                            font.pixelSize: Theme.tiny
                            font.weight: Font.DemiBold
                        }
                        Text {
                            anchors.right: parent.right
                            // (who made it, where it was not the user)
                            text: (mark.modelData.by ? mark.modelData.by + " \u00b7 " : "") + qsTr("Page %1").arg(mark.modelData.page)
                            textFormat: Text.PlainText
                            color: Theme.soft
                            font.pixelSize: Theme.tiny
                        }
                    }
                    Text {
                        id: words
                        width: parent.width
                        visible: text !== ""
                        text: mark.modelData.text
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        maximumLineCount: 4
                        elide: Text.ElideRight
                        color: Theme.ink
                        font.pixelSize: 15
                        lineHeight: 1.12
                    }
                    Row {
                        width: parent.width
                        visible: mark.modelData.comment !== ""
                        spacing: 6
                        Icon { y: 1; name: "comment"; size: 16; color: Theme.accent }
                        Loader {
                            width: parent.width - 22
                            sourceComponent: mark.modelData.comment.includes("$") ? formulas : plain
                            Component {
                                id: plain
                                Text {
                                    text: mark.modelData.comment
                                    textFormat: Text.PlainText
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 6
                                    elide: Text.ElideRight
                                    color: Theme.ink
                                    font.pixelSize: Theme.small
                                }
                            }
                            Component {
                                id: formulas
                                FormulaText {
                                    objectName: "commentFormulas"
                                    text: mark.modelData.comment
                                    color: Theme.ink
                                    pixelSize: Theme.small
                                }
                            }
                        }
                    }
                }
            }
        }
        Nothing { visible: annotations.visible && annotations.count === 0; name: "highlight"; text: qsTr("Nothing is marked in this PDF yet.") }
        T.ScrollIndicator.vertical: Slim {}
    }

    component Nothing: Column {
        property alias name: sign.name
        property alias text: words.text
        parent: tabs.parent
        anchors.centerIn: parent
        width: parent.width - 80
        spacing: 12
        Icon { id: sign; anchors.horizontalCenter: parent.horizontalCenter; size: 36; color: Theme.faint }
        Text {
            id: words
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: Theme.soft
            font.pixelSize: 15
        }
    }
}
