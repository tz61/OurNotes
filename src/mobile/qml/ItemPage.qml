import QtQuick
import QtQuick.Controls.Material
import QtQuick.Layouts
import OurNotesMobile

Page {
    id: page
    objectName: "itemPage"
    required property string key
    property var item: ({ files: [], notes: [], tags: [] })
    function load() {
        const it = App.item(key)
        if (it.key === undefined)
            StackView.view.pop()
        else
            item = it
    }
    Component.onCompleted: load()
    Connections {
        target: App
        function onRevisionChanged() { page.load() }
    }

    header: ToolBar {
        topPadding: window.safeTop
        leftPadding: window.safeLeft + 4
        rightPadding: window.safeRight + 4
        RowLayout {
            anchors.fill: parent
            IconButton { name: "prev"; label: qsTr("Back"); onClicked: page.StackView.view.pop() }
            Label { Layout.fillWidth: true; text: page.item.type ?? ""; elide: Text.ElideRight; font.pixelSize: 17 }
        }
    }

    component Section: Label {
        Layout.topMargin: 12
        font.bold: true
        opacity: 0.7
    }
    component Row_: ItemDelegate {
        property string iconName
        Layout.fillWidth: true
        leftPadding: 0
        contentItem: RowLayout {
            spacing: 12
            Image {
                source: "image://icon/" + iconName
                sourceSize: Qt.size(72, 72)
                Layout.preferredWidth: 24
                Layout.preferredHeight: 24
            }
            Label { Layout.fillWidth: true; text: parent.parent.text; textFormat: Text.PlainText; wrapMode: Text.Wrap }
        }
    }

    Flickable {
        maximumFlickVelocity: 8000  // (iOS: 2500 without it)
        anchors.fill: parent
        contentHeight: column.height + 32 + window.safeBottom
        ColumnLayout {
            id: column
            x: 16 + window.safeLeft
            y: 16
            width: Math.min(parent.width - 32 - window.safeLeft - window.safeRight, 820)
            spacing: 6
            Label {
                objectName: "itemTitle"
                Layout.fillWidth: true
                text: page.item.title ?? ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                font.pixelSize: 21
                font.bold: true
            }
            Label {
                Layout.fillWidth: true
                visible: text !== ""
                text: page.item.creators ?? ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
            }
            Label {
                Layout.fillWidth: true
                visible: text !== ""
                text: [page.item.publication, page.item.date].filter(s => s).join(" · ")
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                opacity: 0.7
            }
            Label {
                readonly property string address: page.item.doi ? "https://doi.org/" + page.item.doi : page.item.url ?? ""
                Layout.fillWidth: true
                visible: /^https?:/.test(address)
                text: address
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: Material.accent
                TapHandler { onTapped: Qt.openUrlExternally(parent.address) }
            }
            Section { text: qsTr("Files"); visible: page.item.files.length > 0 }
            Repeater {
                model: page.item.files
                Row_ {
                    required property var modelData
                    iconName: modelData.pdf ? "type-pdf" : modelData.url !== "" ? "type-link" : "type-file"
                    text: modelData.title + (modelData.pdf && !modelData.here ? qsTr("  (downloaded when opened)") : "")
                    enabled: modelData.pdf || /^https?:/.test(modelData.url)
                    onClicked: modelData.pdf ? window.openPdf(modelData.key) : Qt.openUrlExternally(modelData.url)
                }
            }
            Section { text: qsTr("Notes"); visible: page.item.notes.length > 0 }
            Repeater {
                model: page.item.notes
                Row_ {
                    required property var modelData
                    iconName: "type-note"
                    text: modelData.title
                    onClicked: window.openNote(modelData.key)
                }
            }
            Section { text: qsTr("Tags"); visible: page.item.tags.length > 0 }
            Flow {
                Layout.fillWidth: true
                spacing: 6
                Repeater {
                    model: page.item.tags
                    Rectangle {
                        required property string modelData
                        width: tag.implicitWidth + 20
                        height: 28
                        radius: 14
                        color: Qt.alpha(page.Material.foreground, 0.1)
                        Label { id: tag; anchors.centerIn: parent; text: modelData; textFormat: Text.PlainText; font.pixelSize: 13 }
                    }
                }
            }
            Section { text: qsTr("Abstract"); visible: (page.item.abstract ?? "") !== "" }
            Label {
                Layout.fillWidth: true
                text: page.item.abstract ?? ""
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                lineHeight: 1.2
            }
        }
        ScrollBar.vertical: ScrollBar {}
    }
}
