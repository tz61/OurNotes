import QtQuick
import QtQuick.Templates as T
import OurNotesMobile

// What was changed on two devices at once: which side is in the library, and what the other
// one had.
ScrollPage {
    id: page
    objectName: "conflictsPage"
    function again() { return ["ConflictsPage", {}] }
    title: qsTr("Sync Conflicts")
    property int read: 0
    Connections { target: App.tools; function onConflictsChanged() { ++page.read } }
    readonly property var all: { page.read; return App.tools.conflicts() }
    Nothing {
        visible: page.all.length === 0
        icon_: "check"
        text: qsTr("No conflicts were recorded.")
    }
    Card {
        visible: page.all.length > 0
        remark: qsTr("Changed here and on another device before the two had synced. One side is in the library; the other is kept here to look at and to copy from.")
        Repeater {
            model: page.all
            CardRow {
                required property var modelData
                required property int index
                objectName: "conflict"
                line: index > 0
                icon_: modelData.kind === "collection" ? "folder" : modelData.kind === "annotation" ? "highlight" : Theme.kindIcon(modelData.kind)
                iconColor: Theme.kindColor(modelData.kind)
                text: modelData.kept ? modelData.here : modelData.there
                subtitle: [modelData.kindName, modelData.when, modelData.kept ? qsTr("this device's kept") : qsTr("the other device's kept")].join(" · ")
                leads: true
                onClicked: both.show(modelData)
            }
        }
    }
    PillButton {
        objectName: "forgetConflicts"
        visible: page.all.length > 0
        width: parent.width
        kind: "quiet"
        text: qsTr("Clear List")
        onClicked: forget.open()
    }
    AskDialog {
        id: forget
        title: qsTr("Clear the List?")
        words: qsTr("The library stays as it is. What was replaced is no longer to be found here.")
        yes: qsTr("Clear")
        danger: true
        onAccepted: App.tools.forgetConflicts()
    }
    Sheet {
        id: both
        objectName: "bothSides"
        property var what: ({ kept: true })
        property var sides: ({ here: "", there: "" })
        share: 0.8
        list: sides_
        title: what.kindName ?? ""
        function show(conflict) {
            what = conflict
            sides = App.tools.conflict(conflict.id)
            sides_.contentY = 0
            open()
        }
        component Side: Card {
            id: side
            property string words
            property bool gone
            color: Theme.raised
            Item {
                width: parent.width
                height: text.height + 30 + (copy.visible ? 40 : 0)
                TextEdit {
                    id: text
                    objectName: "side"
                    Component.onCompleted: App.letScroll(this)
                    x: 16
                    y: 14
                    width: parent.width - 32
                    text: side.words
                    textFormat: TextEdit.PlainText
                    color: side.gone ? Theme.soft : Theme.ink
                    selectionColor: Theme.accent
                    selectedTextColor: Theme.overAccent
                    readOnly: true
                    wrapMode: TextEdit.Wrap
                    font.pixelSize: 15
                }
                IconButton {
                    id: copy
                    visible: !side.gone
                    anchors.right: parent.right
                    anchors.rightMargin: 4
                    anchors.bottom: parent.bottom
                    name: "copy"
                    label: qsTr("Copy")
                    iconSize: 20
                    color: Theme.soft
                    onClicked: { App.copy(side.words); window.say(qsTr("Copied")) }
                }
            }
        }
        Flickable {
            id: sides_
            anchors.fill: parent
            contentHeight: cards.height + 32 + window.safeBottom
            clip: true
            Column {
                id: cards
                x: Theme.pad
                width: parent.width - 2 * Theme.pad
                spacing: 20
                Side {
                    title: both.what.kept ? qsTr("This device's: kept") : qsTr("The other device's: kept")
                    words: (both.what.kept ? both.sides.here : both.sides.there) ?? ""
                    gone: words === qsTr("(deleted)")
                }
                Side {
                    title: both.what.kept ? qsTr("The other device's: replaced") : qsTr("This device's: replaced")
                    words: (both.what.kept ? both.sides.there : both.sides.here) ?? ""
                    gone: words === qsTr("(deleted)")
                }
            }
            T.ScrollIndicator.vertical: Slim {}
        }
    }
}
