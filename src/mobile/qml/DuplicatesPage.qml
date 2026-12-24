import QtQuick
import QtQuick.Templates as T
import QtQuick.Layouts
import OurNotesMobile

// Items there more than once, to be made one: that kept is chosen, the oldest to begin with.
ScrollPage {
    id: page
    objectName: "duplicatesPage"
    function again() { return ["DuplicatesPage", {}] }
    title: qsTr("Duplicate Items")
    readonly property var groups: { App.revision; return App.tools.duplicates() }
    Nothing {
        visible: page.groups.length === 0
        icon_: "check"
        text: qsTr("No item of this library is there twice.")
    }
    Text {
        visible: page.groups.length > 0
        width: parent.width
        text: App.editable ? qsTr("Touch the one to keep. The notes, files, tags and collections of the others go to it, and what it does not say itself.")
            : qsTr("This library can only be read.")
        color: Theme.soft
        font.pixelSize: 15
        lineHeight: 1.15
        wrapMode: Text.Wrap
    }
    Repeater {
        model: page.groups
        Card {
            id: group
            required property var modelData
            property int keep: 0
            objectName: "group"
            Repeater {
                model: group.modelData
                T.AbstractButton {
                    id: row
                    required property var modelData
                    required property int index
                    objectName: "duplicate"
                    readonly property bool kept: App.editable && group.keep === index
                    width: parent ? parent.width : 0
                    implicitHeight: Math.max(80, content.implicitHeight + 22)
                    Accessible.role: Accessible.RadioButton
                    Accessible.checked: kept
                    Accessible.name: modelData.title + ", " + modelData.about
                    onClicked: App.editable ? group.keep = index : window.openDetails(modelData.key)
                    background: Item {
                        Rectangle { visible: row.index > 0; x: 70; width: parent.width - x; height: 1; color: Theme.line }
                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: 4
                            radius: 12
                            color: Theme.ink
                            opacity: row.down ? 0.06 : 0
                        }
                    }
                    contentItem: RowLayout {
                        id: content
                        spacing: 0
                        Cover {
                            Layout.leftMargin: 14
                            Layout.rightMargin: 12
                            implicitWidth: 44
                            implicitHeight: 56
                            source: row.modelData.cover
                            kind: row.modelData.kind
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3
                            Text {
                                Layout.fillWidth: true
                                text: row.modelData.title
                                textFormat: Text.PlainText
                                color: Theme.ink
                                font.pixelSize: Theme.body
                                font.weight: Font.Medium
                                wrapMode: Text.Wrap
                                maximumLineCount: 2
                                elide: Text.ElideRight
                            }
                            Repeater {
                                model: [row.modelData.subtitle, row.modelData.about]
                                Text {
                                    required property string modelData
                                    Layout.fillWidth: true
                                    visible: modelData !== ""
                                    text: modelData
                                    textFormat: Text.PlainText
                                    color: Theme.soft
                                    font.pixelSize: 13
                                    wrapMode: Text.Wrap
                                    maximumLineCount: 2
                                    elide: Text.ElideRight
                                }
                            }
                        }
                        IconButton {
                            name: "info"
                            label: qsTr("Details")
                            iconSize: 21
                            color: Theme.faint
                            onClicked: window.openDetails(row.modelData.key)
                        }
                        Item {
                            visible: App.editable
                            Layout.rightMargin: 14
                            implicitWidth: 26
                            implicitHeight: 26
                            Rectangle {
                                anchors.fill: parent
                                radius: 13
                                color: row.kept ? Theme.accent : "transparent"
                                border.width: row.kept ? 0 : 2
                                border.color: Theme.faint
                                Icon { visible: row.kept; anchors.centerIn: parent; name: "check"; size: 18; color: Theme.overAccent }
                            }
                        }
                    }
                }
            }
            PillButton {
                objectName: "merge"
                visible: App.editable
                x: 12
                width: parent.width - 24
                icon_: "merge"
                kind: "quiet"
                text: qsTr("Merge %1 Items").arg(group.modelData.length)
                onClicked: {
                    ask.keep = group.modelData[group.keep]
                    ask.others = group.modelData.filter((d, i) => i !== group.keep).map(d => d.key)
                    ask.open()
                }
            }
            Item { visible: App.editable; width: 1; height: 12 }
        }
    }
    AskDialog {
        id: ask
        objectName: "askMerge"
        property var keep: ({})
        property var others: []
        title: qsTr("Merge %1 Items?").arg(others.length + 1)
        words: qsTr("\"%1\" gets the notes, attachments, tags and collections of the others; those go to the trash.").arg(keep.title ?? "")
        yes: qsTr("Merge")
        onAccepted: if (App.tools.merge(keep.key, others)) window.say(qsTr("Merged"))
    }
}
